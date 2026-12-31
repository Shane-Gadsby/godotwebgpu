/**************************************************************************/
/*  canvas_painter.cpp                                                    */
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

#include "canvas_painter.h"

#include "../layout/glyph_cache.h"
#include "../layout/layout_frame.h"
#include "../style/css_values.h"
#include "display_list_builder.h"
#include "element_draw.h"
#include "filter_effects.h"
#include "glyph_quad_cache.h"
#include "paint_debug.h"
#include "projection_layer.h"

#include "core/io/image.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "scene/resources/font.h"
#include "servers/rendering/rendering_server.h"
#include "servers/text/text_server.h"

namespace HtmlUI {

// The single canvas shader every painted box goes through. See the comment on CanvasPainter for why.
//
// Data layout of one op row: 64 floats = 16 "vec4 slots" (slot k = floats 4k..4k+3), each float stored as the four bytes
// of its IEEE bits in one RGBA8 texel. Slot 15.x is the op kind: 0 box, 1 shadow, 2 gradient.
//   box:      0 centre+half size, 1 radii TL.xy TR.xy, 2 radii BR.xy BL.xy, 3 border widths t r b l, 4 background,
//             5..8 border colours t r b l, 9 border styles t r b l
//   shadow:   0..2 the blurred shape (centre+half, radii), 3 colour, 4 (sigma, inset, 0, 0), 5..7 the mask shape
//   gradient: 0..2 clip shape, 3 (gradient kind, repeating, stop count, 0), 4 tile rect, 5 parameters, 6 (repeat x, repeat y,
//             first stop, last stop), 7..10 stop positions, 11 the period of repeated tiles (0: the tile's size; mask-repeat: space);
//             the NEXT row holds the stop colours, one per texel.
static const char *PAINTER_SHADER = R"(
shader_type canvas_item;

uniform sampler2D ops : filter_nearest, repeat_disable;

// WebGPU promises only 16 variables between the stages, a variable is a whole vec4 whatever it holds, and the canvas shader keeps up to
// five for itself (1225). So the small ones share: at most 11 here, counting v_s5 to v_s7.
// v_op_ih.xy is the op's place in the texture (UV), v_pos_clip.xy the pixel in the item's space, v_pos_clip.zw the same in the space of the
// clip the run is under (AMB only). No #define for them: this text goes straight to the rendering server, which has no preprocessor.
varying flat vec4 v_op_ih;
varying vec4 v_pos_clip;
varying flat vec4 v_mod;
// A box's first five slots (shape, radii, border widths, colour), read once per vertex: a pixel of a box would otherwise fetch
// 80 texels for them before any maths (task 219). Zero for anything that is not a box.
varying flat vec4 v_b0;
varying flat vec4 v_b1;
varying flat vec4 v_b2;
varying flat vec4 v_b3;
varying flat vec4 v_b4;
// v_op_ih.zw is the half size of the part of a box that is its plain background: more than the largest radius and border width from every edge. A
// pixel inside it needs no signed distances. Never under -1 for a box (no pixel is inside a negative size); -1 - kind for any other op.
//@AMB_BEGIN
// What a run gets from the layer or clip it is under, when that is drawn here and not as a canvas group (task 717). A rounded clip:
// the pixel is taken to the clip's own space (the vertex does it: the item's world transform, then the inverse of the clip's), and
// the picture is multiplied by the clip's coverage. A colour-only filter: the colour goes through the filter's matrix. Both are
// the same maths as the group's mask draw and the filter's shader, on the colour the run made, so nothing is drawn offscreen.
uniform vec2 clip_a;
uniform vec2 clip_b;
uniform vec2 clip_o;
uniform vec4 clip_s;
uniform vec4 clip_r1;
uniform vec4 clip_r2;
uniform float clip_on;
uniform vec4 cm_r0;
uniform vec4 cm_r1;
uniform vec4 cm_r2;
uniform vec4 cm_o;
uniform float cm_on;
//@AMB_END
//@FULL_BEGIN
// For a shadow (kind 1), the slots of its row that the box does not use: its first five go in v_b0 to v_b4, read once
// per vertex too, so a shadow's pixel fetches nothing (it was 33 texels).
varying flat vec4 v_s5;
varying flat vec4 v_s6;
varying flat vec4 v_s7;
//@FULL_END

float fl(ivec2 b, int i) {
	uvec4 t = uvec4(texelFetch(ops, b + ivec2(i, 0), 0) * 255.0 + vec4(0.5));
	return uintBitsToFloat(t.x | (t.y << 8u) | (t.z << 16u) | (t.w << 24u));
}

vec4 f(ivec2 b, int slot) {
	return vec4(fl(b, slot * 4), fl(b, slot * 4 + 1), fl(b, slot * 4 + 2), fl(b, slot * 4 + 3));
}

void vertex() {
	v_op_ih.xy = UV;
	v_mod = COLOR;
	v_pos_clip = vec4(VERTEX, 0.0, 0.0);
	v_b0 = vec4(0.0);
	v_b1 = vec4(0.0);
	v_b2 = vec4(0.0);
	v_b3 = vec4(0.0);
	v_b4 = vec4(0.0);
	v_op_ih.zw = vec2(-1.0);
//@AMB_BEGIN
	vec2 amb_world = (MODEL_MATRIX * vec4(VERTEX, 0.0, 1.0)).xy;
	v_pos_clip.zw = clip_a * amb_world.x + clip_b * amb_world.y + clip_o;
//@AMB_END
//@FULL_BEGIN
	v_s5 = vec4(0.0);
	v_s6 = vec4(0.0);
	v_s7 = vec4(0.0);
//@FULL_END
	if (UV.x <= -3.5) { // a box's plain interior: only its colour (_draw_quad())
		v_mod = COLOR * f(ivec2(floor(UV / TEXTURE_PIXEL_SIZE + vec2(65536.0, 0.0) + vec2(0.5))), 4);
	} else if (UV.x >= 2.0) {
		ivec2 b = ivec2(floor(UV / TEXTURE_PIXEL_SIZE - vec2(65536.0, 0.0) + vec2(0.5))); // (_draw_quad())
//@FULL_BEGIN
		int kind = int(fl(b, 60) + 0.5);
		v_op_ih.zw = vec2(-1.0 - float(kind));
		if (kind == 1) {
			v_b0 = f(b, 0);
			v_b1 = f(b, 1);
			v_b2 = f(b, 2);
			v_b3 = f(b, 3);
			v_b4 = f(b, 4);
			v_s5 = f(b, 5);
			v_s6 = f(b, 6);
			v_s7 = f(b, 7);
		}
		if (kind == 0)
//@FULL_END
		{
			v_b0 = f(b, 0);
			v_b1 = f(b, 1);
			v_b2 = f(b, 2);
			v_b3 = f(b, 3);
			v_b4 = f(b, 4);
			float inset = max(max(max(v_b1.x, v_b1.y), max(v_b1.z, v_b1.w)), max(max(v_b2.x, v_b2.y), max(v_b2.z, v_b2.w)));
			inset = max(inset, max(max(v_b3.x, v_b3.y), max(v_b3.z, v_b3.w)));
			v_op_ih.zw = max(v_b0.zw - vec2(inset), vec2(-1.0));
		}
	}
}

float comp(vec4 v, int i) {
	if (i == 0) {
		return v.x;
	}
	if (i == 1) {
		return v.y;
	}
	if (i == 2) {
		return v.z;
	}
	return v.w;
}

vec4 over(vec4 src, vec4 dst) {
	float a = src.a + dst.a * (1.0 - src.a);
	if (a <= 0.0) {
		return vec4(0.0);
	}
	return vec4((src.rgb * src.a + dst.rgb * dst.a * (1.0 - src.a)) / a, a);
}

// Signed distance to a rounded rectangle with elliptical corners (negative inside). p is relative to the centre, hs the half
// size, r this quadrant's corner radii. The ellipse corner uses the gradient-normalised approximation. `inset` moves a curved
// edge inwards (see shape_sd).
float sd_corner_box(vec2 p, vec2 hs, vec2 r, float inset) {
	vec2 a = abs(p);
	vec2 q = a - (hs - r);
	if (r.x <= 0.01 || r.y <= 0.01) {
		return max(a.x - hs.x, a.y - hs.y);
	}
	if (q.x > 0.0 && q.y > 0.0) {
		float k0 = length(q / r);
		float k1 = length(q / (r * r));
		return k0 * (k0 - 1.0) / max(k1, 0.000001) + inset;
	}
	return max(q.x - r.x, q.y - r.y);
}

vec2 pick_radius(vec2 p, vec4 r1, vec4 r2) {
	if (p.x < 0.0) {
		if (p.y < 0.0) {
			return r1.xy;
		}
		return r2.zw;
	}
	if (p.y < 0.0) {
		return r1.zw;
	}
	return r2.xy;
}

// One corner of a box whose radii may be longer than half a side (a lone large corner: `border-radius: 100% 0 0 0`, whose arc runs
// on past the middle of the box). sg is the corner's direction (-1 or 1 per axis), r its radii. Outside the corner's own rectangle
// it does not constrain the shape (-1e9).
float corner_sd(vec2 p, vec2 hs, vec2 r, vec2 sg, float inset) {
	if (r.x <= 0.01 || r.y <= 0.01) {
		return -1.0e9;
	}
	vec2 q = (p - sg * (hs - r)) * sg;
	if (q.x <= 0.0 || q.y <= 0.0) {
		return -1.0e9;
	}
	float k0 = length(q / r);
	float k1 = length(q / (r * r));
	return k0 * (k0 - 1.0) / max(k1, 0.000001) + inset;
}

float shape_sd_general(vec2 p, vec2 hs, vec4 r1, vec4 r2, float inset) {
	vec2 a = abs(p);
	float d = max(a.x - hs.x, a.y - hs.y);
	d = max(d, corner_sd(p, hs, r1.xy, vec2(-1.0, -1.0), inset));
	d = max(d, corner_sd(p, hs, r1.zw, vec2(1.0, -1.0), inset));
	d = max(d, corner_sd(p, hs, r2.xy, vec2(1.0, 1.0), inset));
	d = max(d, corner_sd(p, hs, r2.zw, vec2(-1.0, 1.0), inset));
	return d;
}

bool has_long_radius(vec4 s, vec4 r1, vec4 r2) {
	return max(max(r1.x, r1.z), max(r2.x, r2.z)) > s.z + 0.01 || max(max(r1.y, r1.w), max(r2.y, r2.w)) > s.w + 0.01;
}

// The distance as the shape is (dashes, shadows, anything measured along the edge).
float shape_sd_exact(vec2 pos, vec4 s, vec4 r1, vec4 r2) {
	vec2 p = pos - s.xy;
	if (has_long_radius(s, r1, r2)) {
		return shape_sd_general(p, s.zw, r1, r2, 0.0);
	}
	return sd_corner_box(p, s.zw, pick_radius(p, r1, r2), 0.0);
}

// The distance a coverage is made from. Skia fills a rounded rectangle's curves as a path flattened to chords, which lie inside the
// arc: measured against Chrome 159 (circles 10 to 200 px, radii 2 to 40 px) its curved edge sits 0.05 px inside the true one on
// average (0.09 at the axes, 0.025 between), so a coverage taken from the true arc is a little heavier at every corner. Straight
// edges are exact in both.
const float ARC_INSET = 0.05;

float shape_sd(vec2 pos, vec4 s, vec4 r1, vec4 r2) {
	vec2 p = pos - s.xy;
	if (has_long_radius(s, r1, r2)) {
		return shape_sd_general(p, s.zw, r1, r2, ARC_INSET);
	}
	return sd_corner_box(p, s.zw, pick_radius(p, r1, r2), ARC_INSET);
}

float cov(float d, float aa) {
	return clamp(0.5 - d / aa, 0.0, 1.0);
}

//@FULL_BEGIN
// ---- Dashed and dotted border sides, as Blink draws them (box_border_painter.cc DrawDashedOrDottedBoxSide, styled_stroke_data.cc) ----
// A side is a line along its centre, from one corner of the outer box to the other, `w` thick: a Skia dash with butt caps (dashes, and
// dots up to 3 px) or with round caps and a zero-length dash (dots over 3 px). L is the side's length in whole pixels.

// How much of the dashes that start at 0 (dash d, period p) lies in [0, x].
float dash_total(float x, float d, float p) {
	float k = floor(x / p);
	return k * d + min(x - k * p, d);
}

// The length of [x0, x1] (inside the line, 0 <= x0) covered by dashes starting at 0 with dash d and period p.
float dash_len(float x0, float x1, float d, float p) {
	if (x1 <= x0) {
		return 0.0;
	}
	return dash_total(x1, d, p) - dash_total(x0, d, p);
}

// The same on a closed path of length lf: what lies past either end continues on the other.
float dash_len_closed(float x0, float x1, float lf, float d, float p) {
	float on = dash_len(max(x0, 0.0), min(x1, lf), d, p);
	if (x1 > lf) {
		on += dash_len(0.0, x1 - lf, d, p);
	}
	if (x0 < 0.0) {
		on += dash_len(lf + x0, lf, d, p);
	}
	return on;
}

// SelectBestDashGap: the gap nearest g0 that lets dashes of length d end both ends of a line L long (a closed path of length L has
// as many gaps as dashes).
float best_gap(float L, float d, float g0, bool closed) {
	float avail = closed ? L : L + g0;
	float n0 = floor(avail / (d + g0));
	float n1 = n0 + 1.0;
	float gaps0 = closed ? n0 : n0 - 1.0;
	float gaps1 = closed ? n1 : n1 - 1.0;
	float gap1 = (L - n1 * d) / gaps1;
	if (gaps0 <= 0.0) {
		return gap1;
	}
	float gap0 = (L - n0 * d) / gaps0;
	return (gap1 <= 0.0 || abs(gap0 - g0) < abs(gap1 - g0)) ? gap0 : gap1;
}

float dot_distance(float a, float perp, float first, float step, float kmax, float w) {
	float k = clamp(floor((a - first) / step + 0.5), 0.0, kmax);
	float dd = length(vec2(a - (first + k * step), perp - 0.5 * w));
	// The pixel one dot over can reach too, between two dots.
	float k2 = (a - first) / step - k > 0.0 ? k + 1.0 : k - 1.0;
	if (k2 >= 0.0 && k2 <= kmax) {
		dd = min(dd, length(vec2(a - (first + k2 * step), perp - 0.5 * w)));
	}
	return dd;
}

// The ink share of a pixel (interval [a - h, a + h] along the line, perp px from the outer edge) of a dashed or dotted side of
// thickness w and length L (whole pixels). closed is a stroked closed path (a rounded box), lf its true length, a the arc length.
float dash_side(float a, float perp, float L, float lf, float w, bool dotted, float h, float aa, bool closed) {
	w = floor(w + 0.5);
	if (dotted && w > 3.0) {
		// Round dots: a zero-length dash with round caps, step gap + w. A line starts and ends w / 2 in so the caps stay inside.
		float step = 2.0 * w;
		if (L >= 2.0 * w) {
			step = best_gap(L, w, w, closed) + w - 0.01;
		}
		float kmax = closed ? floor(lf / step) : floor((L - w) / step);
		float first = closed ? 0.0 : 0.5 * w; // a closed path is not shortened by the cap
		float dd = dot_distance(a, perp, first, step, kmax, w);
		if (closed) {
			dd = min(dd, dot_distance(a > 0.5 * lf ? a - lf : a + lf, perp, first, step, kmax, w));
		}
		return clamp(0.5 + (0.5 * w - dd) / aa, 0.0, 1.0);
	}
	float x0 = a - h;
	float x1 = a + h;
	if (dotted) {
		// Dots of 1 to 3 px are dashes of w with a gap of w, and whole dots forced at both ends (EnforceDotsAtEndpoints).
		float p1 = 0.0;
		float p2 = L;
		float cover = 0.0;
		if (!closed) {
			float m4 = mod(L, 4.0);
			float m6 = mod(L, 6.0);
			bool start_dot = false;
			bool end_dot = false;
			float start_growth = 0.0;
			float start_off = 0.0;
			float end_growth = 0.0;
			if ((w == 1.0 && mod(L, 2.0) == 0.0) || (w == 3.0 && m6 == 0.0)) {
				start_dot = true;
				start_growth = 1.0;
				start_off = 1.0;
			}
			if ((w == 2.0 && (m4 == 0.0 || m4 == 1.0)) || (w == 3.0 && (m6 == 1.0 || m6 == 2.0))) {
				start_dot = true;
				start_off = -1.0;
			}
			if ((w == 2.0 && m4 == 0.0) || (w == 3.0 && m6 == 1.0)) {
				end_dot = true;
			}
			if ((w == 2.0 && m4 == 3.0) || (w == 3.0 && (m6 == 4.0 || m6 == 5.0))) {
				start_dot = true;
				start_off = 1.0;
			}
			if (w == 3.0 && m6 == 5.0) {
				end_dot = true;
			} else if (w == 3.0 && m6 == 0.0) {
				end_dot = true;
				end_growth = 1.0;
			}
			if (start_dot) {
				cover += max(min(x1, w + start_growth) - max(x0, 0.0), 0.0) / (x1 - x0);
				p1 = 2.0 * w + start_off;
			}
			if (end_dot) {
				cover += max(min(x1, L) - max(x0, L - w - end_growth), 0.0) / (x1 - x0);
				p2 = L - (w + end_growth + 1.0);
			}
		}
		float dl = w;
		bool solid = L <= 2.0 * w;
		float whole = 3.0 * w + (closed ? w : 0.0);
		if (!solid && L <= whole) {
			dl = w * L / whole;
		}
		if (closed) {
			cover += solid ? 1.0 : dash_len_closed(x0, x1, lf, dl, 2.0 * dl) / (x1 - x0);
		} else {
			float lo = max(x0, min(p1, p2));
			float hi = min(x1, max(p1, p2));
			if (hi > lo) {
				cover += (solid ? hi - lo : dash_len(lo - p1, hi - p1, dl, 2.0 * dl)) / (x1 - x0);
			}
		}
		return clamp(cover, 0.0, 1.0);
	}
	// Dashes: 3w long with a gap of 2w (up to 2 px), else 2w with a gap of w; the gap is fitted so that both ends are dashes.
	float d = w >= 3.0 ? 2.0 * w : 3.0 * w;
	float g = w >= 3.0 ? w : 2.0 * w;
	if (L <= 2.0 * d) {
		return 1.0;
	}
	float two = 2.0 * d + g + (closed ? g : 0.0);
	if (L <= two) {
		float mul = L / two;
		d *= mul;
		g *= mul;
	} else {
		g = best_gap(L, d, g, closed);
	}
	if (closed) {
		return dash_len_closed(x0, x1, lf, d, d + g) / (x1 - x0);
	}
	return dash_len(max(x0, 0.0), x1, d, d + g) / (x1 - x0);
}

// Quarter of an ellipse's perimeter (Ramanujan's approximation; Skia's measure of a conic comes out the same to a fraction of a pixel).
float quarter_len(vec2 r) {
	return 0.25 * 3.14159265 * (3.0 * (r.x + r.y) - sqrt((3.0 * r.x + r.y) * (r.x + 3.0 * r.y)));
}

// The share (0 to 1) of an elliptical quarter's length that lies before the angle t (0 to pi / 2), for the point (a sin t, b cos t),
// whose speed is sqrt(a^2 cos^2 t + b^2 sin^2 t); four Gauss-Legendre nodes are exact to well under a thousandth of a pixel for
// these arcs. Skia's dash walks the true arc length, which is not linear in the angle when a != b.
float ell_speed(float u, float a, float b) {
	float s = sin(u);
	float c = cos(u);
	return sqrt(a * a * c * c + b * b * s * s);
}

float ell_arc(float t, float a, float b) {
	float h = 0.5 * t;
	return h * (0.3478548 * (ell_speed(h * (1.0 - 0.8611363), a, b) + ell_speed(h * (1.0 + 0.8611363), a, b)) + 0.6521452 * (ell_speed(h * (1.0 - 0.3399810), a, b) + ell_speed(h * (1.0 + 0.3399810), a, b)));
}

// The parameter t of the point (a cos t, b sin t) of an ellipse quarter nearest to d (both coordinates positive): where the dash that
// covers d sits along the arc. Skia cuts the dashes across the curve, so they are bounded by normals, not by lines through the centre
// (which slant on an ellipse). Newton's method from the centre's angle.
float ell_foot(float a, float b, vec2 d) {
	float t = atan(d.y * a, d.x * b);
	if (abs(a - b) < 0.01) {
		return t;
	}
	for (int i = 0; i < 5; i++) {
		float s = sin(t);
		float c = cos(t);
		float f = (b * b - a * a) * s * c + a * d.x * s - b * d.y * c;
		float df = (b * b - a * a) * (c * c - s * s) + a * d.x * c + b * d.y * s;
		if (abs(df) > 1e-6) {
			t -= f / df;
		}
		t = clamp(t, 0.0, 1.5707963);
	}
	return t;
}

float ell_share(float t, float a, float b) {
	return ell_arc(t, a, b) / max(ell_arc(1.5707963, a, b), 1e-6);
}

// A rounded box's dashed or dotted side: Blink strokes the whole closed centre line of the border (the outer edge moved in by half
// of each width) with one dash pattern that starts on the top edge, after the top left corner, and runs clockwise
// (DrawCurvedDashedDottedBoxSide); the side only shows through its clip. Returns the ink share of the pixel.
float path_dash(vec4 s, vec4 r1, vec4 r2, vec4 bw, float w, bool dotted, float aa) {
	vec4 h = floor(0.5 * bw); // Blink's centre line is moved in by whole pixels (an integer Outsets)
	vec2 tl = s.xy - s.zw;
	vec2 br = s.xy + s.zw;
	float lc = tl.x + h.w;
	float rc = br.x - h.y;
	float tc = tl.y + h.x;
	float bc = br.y - h.z;
	vec2 c_tl = max(r1.xy - vec2(h.w, h.x), vec2(0.0));
	vec2 c_tr = max(r1.zw - vec2(h.y, h.x), vec2(0.0));
	vec2 c_br = max(r2.xy - vec2(h.y, h.z), vec2(0.0));
	vec2 c_bl = max(r2.zw - vec2(h.w, h.z), vec2(0.0));
	float e1 = max(rc - lc - c_tl.x - c_tr.x, 0.0);
	float q1 = quarter_len(c_tr);
	float e2 = max(bc - tc - c_tr.y - c_br.y, 0.0);
	float q2 = quarter_len(c_br);
	float e3 = max(rc - lc - c_br.x - c_bl.x, 0.0);
	float q3 = quarter_len(c_bl);
	float e4 = max(bc - tc - c_bl.y - c_tl.y, 0.0);
	float q4 = quarter_len(c_tl);
	float total = e1 + q1 + e2 + q2 + e3 + q3 + e4 + q4;
	vec2 p = v_pos_clip.xy;
	float pos;
	if (c_tl.x > 0.0 && c_tl.y > 0.0 && p.x < lc + c_tl.x && p.y < tc + c_tl.y) {
		vec2 q = vec2((lc + c_tl.x - p.x) / c_tl.x, (tc + c_tl.y - p.y) / c_tl.y);
		pos = total - q4 + ell_share(ell_foot(c_tl.x, c_tl.y, vec2(q.x * c_tl.x, q.y * c_tl.y)), c_tl.y, c_tl.x) * q4;
	} else if (c_tr.x > 0.0 && c_tr.y > 0.0 && p.x > rc - c_tr.x && p.y < tc + c_tr.y) {
		vec2 q = vec2((p.x - (rc - c_tr.x)) / c_tr.x, (tc + c_tr.y - p.y) / c_tr.y);
		pos = e1 + ell_share(ell_foot(c_tr.y, c_tr.x, vec2(q.y * c_tr.y, q.x * c_tr.x)), c_tr.x, c_tr.y) * q1;
	} else if (c_br.x > 0.0 && c_br.y > 0.0 && p.x > rc - c_br.x && p.y > bc - c_br.y) {
		vec2 q = vec2((p.x - (rc - c_br.x)) / c_br.x, (p.y - (bc - c_br.y)) / c_br.y);
		pos = e1 + q1 + e2 + ell_share(ell_foot(c_br.x, c_br.y, vec2(q.x * c_br.x, q.y * c_br.y)), c_br.y, c_br.x) * q2;
	} else if (c_bl.x > 0.0 && c_bl.y > 0.0 && p.x < lc + c_bl.x && p.y > bc - c_bl.y) {
		vec2 q = vec2((lc + c_bl.x - p.x) / c_bl.x, (p.y - (bc - c_bl.y)) / c_bl.y);
		pos = e1 + q1 + e2 + q2 + e3 + ell_share(ell_foot(c_bl.y, c_bl.x, vec2(q.y * c_bl.y, q.x * c_bl.x)), c_bl.x, c_bl.y) * q3;
	} else {
		float dt = abs(p.y - tc);
		float dr = abs(rc - p.x);
		float db = abs(bc - p.y);
		float dl = abs(p.x - lc);
		float m = min(min(dt, dr), min(db, dl));
		if (m == dt) {
			pos = clamp(p.x - (lc + c_tl.x), 0.0, e1);
		} else if (m == dr) {
			pos = e1 + q1 + clamp(p.y - (tc + c_tr.y), 0.0, e2);
		} else if (m == db) {
			pos = e1 + q1 + e2 + q2 + clamp((rc - c_br.x) - p.x, 0.0, e3);
		} else {
			pos = e1 + q1 + e2 + q2 + e3 + q3 + clamp((bc - c_bl.y) - p.y, 0.0, e4);
		}
	}
	vec4 cs = vec4(0.5 * (lc + rc), 0.5 * (tc + bc), 0.5 * (rc - lc), 0.5 * (bc - tc));
	vec4 cr1 = vec4(c_tl, c_tr);
	vec4 cr2 = vec4(c_br, c_bl);
	float n = shape_sd_exact(p, cs, cr1, cr2);
	return dash_side(pos, abs(n) + 0.5 * w, floor(total), total, w, dotted, 0.5 * aa, aa, true);
}

//@FULL_END

vec4 draw_box(ivec2 b, float aa) {
	vec4 s = v_b0;
	vec4 r1 = v_b1;
	vec4 r2 = v_b2;
	vec4 bw = v_b3;
	vec4 bg = v_b4;
	if (all(lessThan(abs(v_pos_clip.xy - s.xy), v_op_ih.zw - vec2(aa + 0.5)))) {
		return bg;
	}
	float cov_o = cov(shape_sd(v_pos_clip.xy, s, r1, r2), aa);
	// The background and the border are one picture inside the outer shape, and the outer edge's coverage applies to it once (as Blink,
	// which clips the stack, and paints the border as the ring between two shapes): a border over a background that was each
	// covered by the edge's partial coverage held both at the rim, a quarter again as much ink as the edge has.
	vec4 col = bg;
	if (bw.x + bw.y + bw.z + bw.w > 0.0) {
		vec4 is = vec4(s.x + 0.5 * (bw.w - bw.y), s.y + 0.5 * (bw.x - bw.z), s.z - 0.5 * (bw.w + bw.y), s.w - 0.5 * (bw.x + bw.z));
		vec4 ir1 = max(vec4(r1.x - bw.w, r1.y - bw.x, r1.z - bw.y, r1.w - bw.x), vec4(0.0));
		vec4 ir2 = max(vec4(r2.x - bw.y, r2.y - bw.z, r2.z - bw.w, r2.w - bw.z), vec4(0.0));
		float cov_i = 0.0;
		if (is.z > 0.0 && is.w > 0.0) {
			cov_i = cov(shape_sd(v_pos_clip.xy, is, ir1, ir2), aa);
		}
		// The ring between two nested shapes. Where an inner edge lies on the outer one (a side with no border) both coverages
		// are the same partial value at a fractional position, and the old product cov_o * (1 - cov_i) left a faint line there.
		float band = max(cov_o - cov_i, 0.0);
		if (band > 0.0) {
			vec2 tl = s.xy - s.zw;
			vec2 br = s.xy + s.zw;
			float rt = bw.x > 0.0 ? (v_pos_clip.y - tl.y) / bw.x : 1000000.0;
			float rr = bw.y > 0.0 ? (br.x - v_pos_clip.x) / bw.y : 1000000.0;
			float rb = bw.z > 0.0 ? (br.y - v_pos_clip.y) / bw.z : 1000000.0;
			float rl = bw.w > 0.0 ? (v_pos_clip.x - tl.x) / bw.w : 1000000.0;
			int side = 0;
			float m = rt;
			// On the 45 degree mitre of equal widths a pixel centre lies exactly on the line: without the margin, the rounding of
			// v_pos_clip.xy (which differs with the quad the pixel is in) would choose the side. A tie goes to the earlier side.
			if (rr < m - 0.001) {
				side = 1;
				m = rr;
			}
			if (rb < m - 0.001) {
				side = 2;
				m = rb;
			}
			if (rl < m - 0.001) {
				side = 3;
				m = rl;
			}
			float u = clamp(m, 0.0, 1.0);
			float w = comp(bw, side);
			float along = (side == 0 || side == 2) ? v_pos_clip.x - tl.x : v_pos_clip.y - tl.y;
			vec4 bc = f(b, 5 + side);
			int st = int(fl(b, 36 + side) + 0.5);
			float sc = 1.0;
//@FULL_BEGIN
			if (st == 3 || st == 4) {
				float sl = (side == 0 || side == 2) ? 2.0 * s.z : 2.0 * s.w;
				sc = dash_side(along, m * w, floor(sl + 0.5), sl, w, st == 4, 0.5 * aa, aa, false);
				// A side whose inner edge has a rounded end is drawn along the whole rounded path.
				bool curved = false;
				if (side == 0) {
					curved = max(max(ir1.x, ir1.y), max(ir1.z, ir1.w)) > 0.0;
				} else if (side == 1) {
					curved = max(max(ir1.z, ir1.w), max(ir2.x, ir2.y)) > 0.0;
				} else if (side == 2) {
					curved = max(max(ir2.x, ir2.y), max(ir2.z, ir2.w)) > 0.0;
				} else {
					curved = max(max(ir2.z, ir2.w), max(ir1.x, ir1.y)) > 0.0;
				}
				if (curved) {
					sc = path_dash(s, r1, r2, bw, w, st == 4, aa);
				}
			} else if (st == 5) {
				if (w >= 3.0 && u > 0.3333 && u < 0.6667) {
					sc = 0.0;
				}
			} else if (st >= 6) {
				// groove, ridge, inset and outset (Blink's BoxBorderPainter): each band is the colour made darker or lighter,
				// by the same rules as Color::Dark() and Color::Light(); black is the one special case (dark 0x54, light 0xa8).
				bool tl = (side == 0 || side == 3);
				bool dark = false;
				if (st == 6) {
					dark = tl ? u < 0.5 : u >= 0.5;
				} else if (st == 7) {
					dark = tl ? u >= 0.5 : u < 0.5;
				} else if (st == 8) {
					dark = tl;
				} else {
					dark = !tl;
				}
				float v = max(bc.r, max(bc.g, bc.b));
				if (v <= 0.0) {
					bc.rgb = vec3(dark ? 0.3294 : 0.6588);
				} else if (dark) {
					// Too dark already (nearer black than 0x202020): left alone, as Blink does.
					if (dot(bc.rgb, bc.rgb) > 3.0 * 0.0156) {
						bc.rgb *= max(0.0, (v - 0.33) / v);
					}
				} else {
					vec3 w = vec3(1.0) - bc.rgb;
					if (dot(w, w) > 3.0 * 0.0062) { // not nearer white than 0xEBEBEB
						bc.rgb *= min(1.0, v + 0.33) / v;
					}
				}
			}
//@FULL_END
			col = over(vec4(bc.rgb, bc.a * (band / max(cov_o, 0.0001)) * sc), col);
		}
	}
	col.a *= cov_o;
	return col;
}

//@FULL_BEGIN
// The Gaussian's cumulative distribution (Abramowitz and Stegun 7.1.26 for the error function, 1.5e-7 off).
float gauss_cdf(float t) {
	float x = abs(t) * 0.70710678;
	float k = 1.0 / (1.0 + 0.3275911 * x);
	float e = 1.0 - (((((1.061405429 * k - 1.453152027) * k) + 1.421413741) * k - 0.284496736) * k + 0.254829592) * k * exp(-x * x);
	return t < 0.0 ? 0.5 * (1.0 - e) : 0.5 * (1.0 + e);
}

vec4 draw_shadow(float aa) {
	vec4 s0 = v_b0;
	vec4 r1 = v_b1;
	vec4 r2 = v_b2;
	vec4 c = v_b3;
	vec4 prm = v_b4;
	vec4 s1 = v_s5;
	vec4 q1 = v_s6;
	vec4 q2 = v_s7;
	float sigma = max(prm.x, aa * 0.5);
	float d0 = shape_sd_exact(v_pos_clip.xy, s0, r1, r2);
	float g = 1.0 / (1.0 + exp(clamp(1.702 * d0 / sigma, -30.0, 30.0)));
	if (prm.x <= 0.0) {
		g = cov(d0, aa); // a shadow with no blur is a shape with an edge a pixel wide, as the box's own, not the logistic's tails
	} else if (max(max(r1.x, r1.y), max(max(r1.z, r1.w), max(max(r2.x, r2.y), max(r2.z, r2.w)))) <= 0.0) {
		// A box with square corners blurred by a Gaussian is the product of two one-dimensional blurs, exactly as Chrome makes it. The
		// distance to the box (above) is right along a side but leaves creases along the diagonals of a big blur (task 747).
		vec2 p = v_pos_clip.xy - s0.xy;
		vec2 hw = max(s0.zw, vec2(0.0));
		vec2 lo = vec2(gauss_cdf((p.x + hw.x) / sigma), gauss_cdf((p.y + hw.y) / sigma));
		vec2 hi = vec2(gauss_cdf((p.x - hw.x) / sigma), gauss_cdf((p.y - hw.y) / sigma));
		g = (lo.x - hi.x) * (lo.y - hi.y);
	}
	float m = cov(shape_sd(v_pos_clip.xy, s1, q1, q2), aa);
	float a = prm.y > 0.5 ? (1.0 - g) * m : g * (1.0 - m);
	return vec4(c.rgb, c.a * a);
}

vec4 stop_color(ivec2 b, int i) {
	ivec2 q = b + ivec2(0, 1);
	return f(q, i);
}

float stop_pos(ivec2 b, int i) {
	return fl(b, (7 + i / 4) * 4 + (i - (i / 4) * 4));
}

vec4 gradient_at(ivec2 b, float t, int n) {
	float p0 = stop_pos(b, 0);
	vec4 c0 = stop_color(b, 0);
	if (t <= p0) {
		return c0;
	}
	for (int i = 1; i < 16; i++) {
		if (i >= n) {
			break;
		}
		float p1 = stop_pos(b, i);
		vec4 c1 = stop_color(b, i);
		if (t <= p1) {
			float k = (p1 - p0) <= 0.000001 ? 1.0 : (t - p0) / (p1 - p0);
			vec4 a = vec4(c0.rgb * c0.a, c0.a);
			vec4 d = vec4(c1.rgb * c1.a, c1.a);
			vec4 mixed = mix(a, d, k);
			if (mixed.a <= 0.0) {
				return vec4(0.0);
			}
			return vec4(mixed.rgb / mixed.a, mixed.a);
		}
		p0 = p1;
		c0 = c1;
	}
	return c0;
}

vec4 draw_gradient(ivec2 b, float aa) {
	vec4 s = f(b, 0);
	vec4 r1 = f(b, 1);
	vec4 r2 = f(b, 2);
	vec4 hd = f(b, 3);
	vec4 tile = f(b, 4);
	vec4 prm = f(b, 5);
	vec4 rp = f(b, 6);
	float clip = cov(shape_sd(v_pos_clip.xy, s, r1, r2), aa);
	// A colour under the gradient (a rounded box's background colour) shares its coverage: Blink clips the colour and the bottom layer
	// together, once, so the colour does not show through the edge pixels a second time.
	vec4 under = vec4(fl(b, 61), fl(b, 62), fl(b, 63), hd.w);
	vec2 per = vec2(fl(b, 44), fl(b, 45)); // the distance between repeated tiles when it is not the tile's size (mask-repeat: space); 0 where it is
	vec2 period = vec2(per.x > 0.0 ? per.x : tile.z, per.y > 0.0 ? per.y : tile.w);
	vec2 lp = v_pos_clip.xy - tile.xy;
	if (rp.x > 0.5) {
		lp.x = mod(lp.x, period.x);
	}
	if (lp.x < 0.0 || lp.x > tile.z) {
		return vec4(under.rgb, under.a * clip);
	}
	if (rp.y > 0.5) {
		lp.y = mod(lp.y, period.y);
	}
	if (lp.y < 0.0 || lp.y > tile.w) {
		return vec4(under.rgb, under.a * clip);
	}
	float t = 0.0;
	int kind = int(hd.x + 0.5);
	if (kind == 0) {
		t = dot(lp - tile.zw * 0.5, prm.xy) / max(prm.z, 0.0001) + 0.5;
	} else if (kind == 1) {
		t = length((lp - prm.xy) / max(prm.zw, vec2(0.0001)));
	} else {
		float ang = atan(lp.x - prm.x, -(lp.y - prm.y));
		t = (ang - prm.z) / 6.28318530718;
		t = t - floor(t);
	}
	if (hd.y > 0.5) {
		float span = max(rp.w - rp.z, 0.000001);
		t = rp.z + mod(t - rp.z, span);
	}
	vec4 col = gradient_at(b, t, int(hd.z + 0.5));
	col = over(col, under);
	col.a *= clip;
	return col;
}
//@FULL_END

void fragment() {
	if (v_op_ih.x >= 2.0) {
		ivec2 b = ivec2(floor(v_op_ih.xy / TEXTURE_PIXEL_SIZE - vec2(65536.0, 0.0) + vec2(0.5))); // (_draw_quad())
		float aa = max(0.5 * (length(dFdx(v_pos_clip.xy)) + length(dFdy(v_pos_clip.xy))), 0.0001);
		vec4 res;
//@FULL_BEGIN
		int kind = int(max(-1.0 - v_op_ih.z, 0.0) + 0.5);
		if (kind == 0) {
			res = draw_box(b, aa);
		} else if (kind == 1) {
			res = draw_shadow(aa);
		} else {
			res = draw_gradient(b, aa);
		}
//@FULL_END
//@SIMPLE_ONLY res = draw_box(b, aa);
		COLOR = res * v_mod;
	} else if (v_op_ih.x <= -3.5) {
		COLOR = v_mod;
	} else if (v_mod.a < 0.0) {
		// An image drawn as a silhouette (a drop-shadow of an <img> without a canvas group): the picture's alpha, in the colour of the item.
		COLOR = vec4(v_mod.rgb, textureLod(TEXTURE, UV, 0.0).a * -v_mod.a);
	}
//@AMB_BEGIN
	if (cm_on > 0.5) {
		vec3 amb_c = COLOR.rgb;
		COLOR.rgb = clamp(vec3(dot(cm_r0.xyz, amb_c), dot(cm_r1.xyz, amb_c), dot(cm_r2.xyz, amb_c)) + cm_o.xyz, 0.0, 1.0);
	}
	if (clip_on > 0.5) {
		float amb_aa = max(0.5 * (length(dFdx(v_pos_clip.zw)) + length(dFdy(v_pos_clip.zw))), 0.0001);
		COLOR.a *= cov(shape_sd(v_pos_clip.zw, clip_s, clip_r1, clip_r2), amb_aa);
	}
//@AMB_END
}
)";

// PAINTER_SHADER without (or with) what it marks //@AMB_BEGIN..//@AMB_END: the clip and colour matrix a run takes from the layer or clip it is
// under (task 717). Every shader built from it but the two ambient variants is without.
static String painter_shader_text(bool p_ambient) {
	const Vector<String> lines = String(PAINTER_SHADER).split("\n");
	String out;
	bool skipping = false;
	for (const String &line : lines) {
		if (line.begins_with("//@AMB_BEGIN")) {
			skipping = !p_ambient;
		} else if (line.begins_with("//@AMB_END")) {
			skipping = false;
		} else if (!skipping) {
			out += line;
			out += "\n";
		}
	}
	return out;
}

// The shader of a rounded clip's mask item. A canvas group in CLIP_ONLY mode composites its children through the OWNER's draw:
// with no material the engine uses its own clip shader (the owner's alpha masks the group's picture), but a custom material
// replaces that shader, so the owner's own shape was drawn on top and the children never appeared. This variant is the painter
// shader with the engine's clip-children body: the colour is the group's picture (screen texture), the alpha the rounded
// shape's coverage. It is a separate shader because using the screen texture makes the engine copy the back buffer for every
// item that has the material.
// A clip-path polygon, drawn analytically: row 0 holds (vertex count, 1 for even-odd, 0, 0) and kind 3, the vertices follow, two to a
// vec4, 30 to a row, on the rows below it. A vertex at 1e30 ends a ring. The shape is anti-aliased by its distance to the nearest edge.
static const char *POLYGON_SHADER_CODE = R"(
vec4 draw_polygon(ivec2 b, float aa) {
	vec4 h = f(b, 0);
	int n = int(h.x + 0.5);
	vec2 p = v_pos_clip.xy;
	float d2 = 1.0e20;
	int winding = 0;
	int crossings = 0;
	vec2 prev = vec2(0.0);
	bool have = false;
	for (int i = 0; i < 120; i++) {
		if (i >= n) {
			break;
		}
		int k = i % 30;
		vec4 s = f(b + ivec2(0, 1 + i / 30), k / 2);
		vec2 v = (k % 2 == 0) ? s.xy : s.zw;
		if (v.x > 1.0e29) {
			have = false;
			continue;
		}
		if (have) {
			vec2 e = v - prev;
			vec2 w = p - prev;
			float t = clamp(dot(w, e) / max(dot(e, e), 1.0e-12), 0.0, 1.0);
			vec2 dd = w - e * t;
			d2 = min(d2, dot(dd, dd));
			float cr = e.x * w.y - w.x * e.y;
			if (prev.y <= p.y) {
				if (v.y > p.y && cr > 0.0) {
					winding++;
					crossings++;
				}
			} else if (v.y <= p.y && cr < 0.0) {
				winding--;
				crossings++;
			}
		}
		prev = v;
		have = true;
	}
	bool inside = h.y > 0.5 ? (crossings % 2 != 0) : (winding != 0);
	return vec4(1.0, 1.0, 1.0, cov(sqrt(d2) * (inside ? -1.0 : 1.0), aa));
}

)";

static String mask_shader_code() {
	String code = painter_shader_text(false);
	code = code.replace("uniform sampler2D ops : filter_nearest, repeat_disable;", "uniform sampler2D ops : filter_nearest, repeat_disable;\nuniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_nearest;");
	// The group's picture is premultiplied: a child that draws nothing there (a transparent button) stays transparent instead of black.
	code = code.replace("COLOR = res * v_mod;", "vec4 group_pic = textureLod(screen_texture, SCREEN_UV, 0.0);\n\tif (group_pic.a > 0.0001) {\n\t\tgroup_pic.rgb /= group_pic.a;\n\t}\n\tCOLOR = vec4(group_pic.rgb, group_pic.a * res.a);");
	code = code.replace("res = draw_gradient(b, aa);", "res = kind == 3 ? draw_polygon(b, aa) : draw_gradient(b, aa);");
	code = code.replace("void fragment() {", String(POLYGON_SHADER_CODE) + "void fragment() {");
	return code;
}

// The shader of a mask layer (mask-image): the layer is a transparent canvas group, and its own draw (one quad over what the mask can
// let through) multiplies the group's picture (the screen texture) by the mask. The mask is read from rows of the ops texture: row 0
// is the header (slot 0: layer count; slot 1 + k: kind (0 none, 1 gradient, 2 image, 3 polygon, 4 rounded), the layer's row offset, mask-composite, 1 for
// luminance), the layers' rows follow, a gradient as the painter's gradient op (data row and colour row) and an image as one row
// (slots 0..2 clip shape, 4 tile, 5 image size and where its painted region starts, 6 that region in texels, 7 repeat x and y and
// the texture), a polygon (kind 3) as the clip-path polygon's rows, a rounded shape (kind 4) as its clip shape in slots 0..2. Layers combine from the last, the bottom one, up, by Porter-Duff as mask-composite says.
static const char *MASK_LAYER_SHADER_CODE = R"(
uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_nearest;
uniform sampler2D mask_tex0 : filter_linear, repeat_disable;
uniform sampler2D mask_tex1 : filter_linear, repeat_disable;
uniform sampler2D mask_tex2 : filter_linear, repeat_disable;
uniform sampler2D mask_tex3 : filter_linear, repeat_disable;

vec4 mask_texel(int k, vec2 uv) {
	if (k == 0) {
		return textureLod(mask_tex0, uv, 0.0);
	}
	if (k == 1) {
		return textureLod(mask_tex1, uv, 0.0);
	}
	if (k == 2) {
		return textureLod(mask_tex2, uv, 0.0);
	}
	return textureLod(mask_tex3, uv, 0.0);
}

vec2 mask_texture_size(int k) {
	if (k == 0) {
		return vec2(textureSize(mask_tex0, 0));
	}
	if (k == 1) {
		return vec2(textureSize(mask_tex1, 0));
	}
	if (k == 2) {
		return vec2(textureSize(mask_tex2, 0));
	}
	return vec2(textureSize(mask_tex3, 0));
}

vec4 draw_mask_image(ivec2 b, float aa, int k) {
	vec4 s = f(b, 0);
	vec4 r1 = f(b, 1);
	vec4 r2 = f(b, 2);
	vec4 tile = f(b, 4);
	vec4 im = f(b, 5);
	vec4 reg = f(b, 6);
	vec4 rp = f(b, 7);
	vec4 per = f(b, 3);
	vec2 period = vec2(per.x > 0.0 ? per.x : tile.z, per.y > 0.0 ? per.y : tile.w);
	float clip = cov(shape_sd(v_pos_clip.xy, s, r1, r2), aa);
	vec2 lp = v_pos_clip.xy - tile.xy;
	if (rp.x > 0.5) {
		lp.x = mod(lp.x, period.x);
	}
	if (rp.y > 0.5) {
		lp.y = mod(lp.y, period.y);
	}
	// Outside the tile: before it or past it (mask-repeat: space leaves a gap between the tiles).
	if (lp.x < 0.0 || lp.x > tile.z || lp.y < 0.0 || lp.y > tile.w) {
		return vec4(0.0);
	}
	vec2 tp = lp / tile.zw * im.xy - im.zw;
	if (tp.x < 0.0 || tp.y < 0.0 || tp.x > reg.z || tp.y > reg.w) {
		return vec4(0.0);
	}
	// Half a texel inside the region, so that what is packed beside it in an atlas never counts.
	tp = clamp(tp, min(vec2(0.5), reg.zw * 0.5), max(reg.zw - vec2(0.5), reg.zw * 0.5));
	vec4 c = mask_texel(k, (reg.xy + tp) / mask_texture_size(k));
	c.a *= clip;
	return c;
}

float mask_alpha(ivec2 b, float aa) {
	int n = int(f(b, 0).x + 0.5);
	float acc = 0.0;
	for (int k = 8; k >= 0; k--) {
		if (k >= n) {
			continue;
		}
		vec4 d = f(b, 1 + k);
		int kind = int(d.x + 0.5);
		float a = 0.0;
		if (kind != 0) {
			ivec2 rb = b + ivec2(0, int(d.y + 0.5));
			if (kind == 1 || kind == 2) {
				vec4 c = kind == 1 ? draw_gradient(rb, aa) : draw_mask_image(rb, aa, int(f(rb, 7).z + 0.5));
				a = d.w > 0.5 ? dot(c.rgb, vec3(0.2125, 0.7154, 0.0721)) * c.a : c.a;
			} else if (kind == 3) {
				a = draw_polygon(rb, aa).a;
			} else {
				a = cov(shape_sd(v_pos_clip.xy, f(rb, 0), f(rb, 1), f(rb, 2)), aa);
			}
		}
		if (k == n - 1) {
			acc = a;
		} else {
			int op = int(d.z + 0.5);
			if (op == 0) {
				acc = a + acc * (1.0 - a);
			} else if (op == 1) {
				acc = a * (1.0 - acc);
			} else if (op == 2) {
				acc = a * acc;
			} else {
				acc = a * (1.0 - acc) + acc * (1.0 - a);
			}
		}
	}
	return acc;
}

void fragment() {
	ivec2 b = ivec2(floor(v_op_ih.xy / TEXTURE_PIXEL_SIZE - vec2(65536.0, 0.0) + vec2(0.5))); // (_draw_quad())
	float aa = max(0.5 * (length(dFdx(v_pos_clip.xy)) + length(dFdy(v_pos_clip.xy))), 0.0001);
	float m = mask_alpha(b, aa);
	vec4 c = textureLod(screen_texture, SCREEN_UV, 0.0);
	if (c.a > 0.0001) {
		c.rgb /= c.a;
	}
	COLOR = vec4(c.rgb, c.a * m) * v_mod;
}
)";

static String mask_layer_shader_code() {
	String code = painter_shader_text(false);
	const int at = code.find("void fragment() {");
	return code.substr(0, at) + POLYGON_SHADER_CODE + MASK_LAYER_SHADER_CODE;
}

// The simple variant of the painter's shader (task 203): the same text without what PAINTER_SHADER marks //@FULL_BEGIN..//@FULL_END
// (dashes, dots and the other border styles, shadows, gradients and the op kind switch), with the //@SIMPLE_ONLY lines switched on. A run
// of boxes whose borders are none or solid, text and images runs it. The full shader is one big fragment program whose register use
// holds its occupancy down for every pixel, whatever the pixel draws (compiling the three kinds out measured 22% of the GPU time of the
// inventory screen and 29% of the tooltips'). It is made when the first such run is recorded and shared like the full one.
static String simple_shader_code(bool p_ambient) {
	const Vector<String> lines = painter_shader_text(p_ambient).split("\n");
	String out;
	bool skipping = false;
	for (const String &line : lines) {
		if (line.begins_with("//@FULL_BEGIN")) {
			skipping = true;
		} else if (line.begins_with("//@FULL_END")) {
			skipping = false;
		} else if (!skipping) {
			out += line.begins_with("//@SIMPLE_ONLY ") ? line.substr(15) : line;
			out += "\n";
		}
	}
	return out;
}

// Every shader the painter builds, in one table: the code (one function per kind, which is what the baker bakes: see
// CanvasPainter::get_shader_codes()) and the shared RID made from it on first use.
enum SharedShader {
	PS_FULL, // PAINTER_SHADER
	PS_SIMPLE,
	PS_MASK, // rounded clips
	PS_MASK_LAYER, // mask-image
	PS_BLEND, // filter_effects.cpp: mix-blend-mode of a group
	PS_PICTURE, // filter_effects.cpp: a viewport's picture drawn into a canvas group
	PS_PROJECTION, // projection_layer.cpp: the quad of a plane under a 3D transform
	PS_PROJECTION_BLEND, // ... blending with the target behind it (mix-blend-mode)
	PS_FILTER, // filter_effects.cpp: the group variant
	PS_FILTER_BACKDROP, // ... the backdrop one
	PS_FULL_AMBIENT, // PS_FULL with the clip and colour matrix of the layer or clip it is under (task 717)
	PS_SIMPLE_AMBIENT, // PS_SIMPLE with the same; a run of plain rectangles takes this one too
	PS_PAGE_PICTURE, // the picture of a page that has the view's material (task 643): PS_PICTURE that takes the modulate's colour too
	PS_MAX
};

static const char *const SHARED_SHADER_NAMES[PS_MAX] = {
	"painter_full", "painter_simple", "painter_mask", "painter_mask_layer", "blend", "picture", "projection", "projection_blend", "filter", "filter_backdrop", "painter_full_ambient", "painter_simple_ambient", "page_picture"
};

// The page's picture drawn into the canvas group of the view's material. The page layers' own picture shader (PICTURE_SHADER) fades by the
// alpha of what is above it; this one also takes the colour of the view's modulate, which a Control has on everything it draws.
static const char *PAGE_PICTURE_SHADER = R"(
shader_type canvas_item;
render_mode unshaded, blend_premul_alpha;

uniform sampler2D picture : filter_linear, repeat_disable;

void fragment() {
	vec4 t = texture(picture, UV);
	COLOR = vec4(t.rgb * COLOR.rgb, t.a) * COLOR.a;
}
)";

static String shared_shader_code(SharedShader p_kind) {
	switch (p_kind) {
		case PS_FULL:
			return painter_shader_text(false);
		case PS_SIMPLE:
			return simple_shader_code(false);
		case PS_FULL_AMBIENT:
			return painter_shader_text(true);
		case PS_SIMPLE_AMBIENT:
			return simple_shader_code(true);
		case PS_MASK:
			return mask_shader_code();
		case PS_MASK_LAYER:
			return mask_layer_shader_code();
		case PS_BLEND:
			return html_ui_blend_shader_code();
		case PS_PICTURE:
			return html_ui_picture_shader_code();
		case PS_PAGE_PICTURE:
			return String(PAGE_PICTURE_SHADER);
		case PS_PROJECTION:
			return html_ui_projection_shader_code(false);
		case PS_PROJECTION_BLEND:
			return html_ui_projection_shader_code(true);
		case PS_FILTER:
			return html_ui_filter_shader_code(false);
		case PS_FILTER_BACKDROP:
			return html_ui_filter_shader_code(true);
		default:
			break;
	}
	return String();
}

static RID shared_shaders[PS_MAX];

// Where the pixels of a glyph are from the pen, by font, size and glyph (CanvasPainter::_glyph_ink()): asking the text server takes a lock
// and two lookups. A size of -1: cannot be told.
struct GlyphPlaceKey {
	uint64_t font = 0;
	uint64_t glyph = 0;
	static uint32_t hash(const GlyphPlaceKey &p_key) { return hash_one_uint64(p_key.font * 31 + p_key.glyph); }
	bool operator==(const GlyphPlaceKey &p_key) const { return font == p_key.font && glyph == p_key.glyph; }
};

static HashMap<GlyphPlaceKey, Rect2, GlyphPlaceKey> *glyph_places = nullptr; // freed in free_shared_shader()
static HashSet<GlyphPlaceKey, GlyphPlaceKey> *msdf_glyphs_asked = nullptr; // CanvasPainter::_make_msdf_glyphs(), freed there too

// What quads draw with where there is no text beside them (_draw_quad()): white, 4 x 4. Not RenderingServer::get_white_texture(), which
// nothing frees at exit.
static RID &quad_texture_rid() { // (in a function: an extension cannot make a RID while it is being loaded)
	static RID texture;
	return texture;
}

static RID get_quad_texture() {
	RID &texture = quad_texture_rid();
	if (!texture.is_valid()) {
		Vector<uint8_t> white;
		white.resize(4 * 4 * 4);
		white.fill(255);
		texture = RenderingServer::get_singleton()->texture_2d_create(Image::create_from_data(4, 4, false, Image::FORMAT_RGBA8, white));
	}
	return texture;
}

static RID get_shared_shader_rid(SharedShader p_kind) {
	RID &shader = shared_shaders[p_kind];
	if (!shader.is_valid() && RenderingServer::get_singleton()) {
		shader = RenderingServer::get_singleton()->shader_create();
		RenderingServer::get_singleton()->shader_set_code(shader, shared_shader_code(p_kind));
	}
	return shader;
}

static RID get_blend_shader() {
	return get_shared_shader_rid(PS_BLEND);
}

static RID get_picture_shader() {
	return get_shared_shader_rid(PS_PICTURE);
}

static RID get_page_picture_shader() {
	return get_shared_shader_rid(PS_PAGE_PICTURE);
}

static RID get_projection_shader(bool p_blend = false) {
	return get_shared_shader_rid(p_blend ? PS_PROJECTION_BLEND : PS_PROJECTION);
}

static RID get_filter_shader(bool p_backdrop) {
	return get_shared_shader_rid(p_backdrop ? PS_FILTER_BACKDROP : PS_FILTER);
}

static RID get_shared_shader() {
	return get_shared_shader_rid(PS_FULL);
}

static RID get_simple_shader() {
	return get_shared_shader_rid(PS_SIMPLE);
}

static RID get_ambient_shader(bool p_simple) {
	return get_shared_shader_rid(p_simple ? PS_SIMPLE_AMBIENT : PS_FULL_AMBIENT);
}

static RID get_mask_layer_shader() {
	return get_shared_shader_rid(PS_MASK_LAYER);
}

static RID get_shared_mask_shader() {
	return get_shared_shader_rid(PS_MASK);
}

bool CanvasPainter::is_full_shader_made() {
	return shared_shaders[PS_FULL].is_valid();
}

bool CanvasPainter::is_simple_shader_made() {
	return shared_shaders[PS_SIMPLE].is_valid();
}

#ifdef HTML_UI_GDEXTENSION

// The picture of the capture, put into the reader's group. The quad is far larger than any target and the picture is read at the
// target's own pixels, so it needs no place of its own.
static const char *CAPTURE_SHADER = R"(
shader_type canvas_item;
render_mode unshaded, blend_premul_alpha;

uniform sampler2D capture : filter_nearest, repeat_disable;

void fragment() {
	COLOR = textureLod(capture, SCREEN_UV, 0.0);
}
)";

static RID &capture_shader_rid() {
	static RID shader; // made on first use: the extension can have no namespace-scope RID
	return shader;
}

// Stock Godot's Compatibility renderer binds the back buffer's mip levels to a canvas group's own draw only once some material that
// reads them has come up in that canvas (the fork binds them for every blurring group, task 619): without them a blur reads the sharp
// picture and shows it in bands. This material is such a reader, on an item of its own first in the group; its quad has no area.
static const char *MIP_READER_SHADER = R"(
shader_type canvas_item;
render_mode unshaded;

uniform sampler2D screen_texture : hint_screen_texture, filter_linear_mipmap;

void vertex() {
	VERTEX = vec2(0.0);
}

void fragment() {
	COLOR = textureLod(screen_texture, SCREEN_UV, 1.0);
}
)";

static RID &mip_reader_shader_rid() {
	static RID shader;
	return shader;
}

static RID &mip_reader_material_rid() {
	static RID material;
	return material;
}

static RID mip_reader_material() {
	RID &material = mip_reader_material_rid();
	if (!material.is_valid()) {
		RenderingServer *rs = RenderingServer::get_singleton();
		mip_reader_shader_rid() = rs->shader_create();
		rs->shader_set_code(mip_reader_shader_rid(), MIP_READER_SHADER);
		material = rs->material_create();
		rs->material_set_shader(material, mip_reader_shader_rid());
	}
	return material;
}

static RID capture_shader() {
	RID &shader = capture_shader_rid();
	if (!shader.is_valid()) {
		shader = RenderingServer::get_singleton()->shader_create();
		RenderingServer::get_singleton()->shader_set_code(shader, CAPTURE_SHADER);
	}
	return shader;
}

#endif // HTML_UI_GDEXTENSION

void CanvasPainter::free_shared_shader() {
	if (quad_texture_rid().is_valid() && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(quad_texture_rid());
	}
	quad_texture_rid() = RID();
	if (glyph_places) {
		memdelete(glyph_places);
		glyph_places = nullptr;
	}
	if (msdf_glyphs_asked) {
		memdelete(msdf_glyphs_asked);
		msdf_glyphs_asked = nullptr;
	}
#ifdef HTML_UI_GDEXTENSION
	if (capture_shader_rid().is_valid() && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(capture_shader_rid());
	}
	capture_shader_rid() = RID();
	for (RID *rid : { &mip_reader_material_rid(), &mip_reader_shader_rid() }) {
		if (rid->is_valid() && RenderingServer::get_singleton()) {
			RenderingServer::get_singleton()->free_rid(*rid);
		}
		*rid = RID();
	}
#endif
	for (RID &shader : shared_shaders) {
		if (shader.is_valid() && RenderingServer::get_singleton()) {
			RenderingServer::get_singleton()->free_rid(shader);
		}
		shader = RID();
	}
}

void CanvasPainter::get_shader_codes(Vector<Pair<String, String>> &r_codes) {
	for (int i = 0; i < PS_MAX; i++) {
		r_codes.push_back(Pair<String, String>(String("html_ui_") + SHARED_SHADER_NAMES[i], shared_shader_code(SharedShader(i))));
	}
}

bool CanvasPainter::is_available() const {
	// The shaders are made when the first run that needs one is drawn (_full_material(), _setup_run()): each is six canvas
	// variants in the driver, a few MB of heap (task 526), and a page may never draw with the full one.
	return RenderingServer::get_singleton() != nullptr;
}

// The material of the full painter shader, made with the first run or item that takes it.
RID CanvasPainter::_full_material() {
	if (!material.is_valid()) {
		RenderingServer *rs = RenderingServer::get_singleton();
		material = rs->material_create();
		rs->material_set_shader(material, get_shared_shader());
		if (ops_texture.is_valid()) {
			rs->material_set_param(material, "ops", ops_texture);
		}
	}
	return material;
}

void CanvasPainter::free_resources() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	if (material.is_valid()) {
		rs->free_rid(material);
	}
	if (ops_texture.is_valid()) {
		rs->free_rid(ops_texture);
	}
	if (mask_material.is_valid()) {
		rs->free_rid(mask_material);
	}
	if (simple_material.is_valid()) {
		rs->free_rid(simple_material);
	}
	for (const KeyValue<uint64_t, PooledFilter> &kv : filter_pool) {
		rs->free_rid(kv.value.material);
	}
	filter_pool.clear();
	material = RID();
	mask_material = RID();
	simple_material = RID();
	ops_texture = RID();
	tex_pages = 0;
	tex_rows = 0;
}

void CanvasPainter::set_brightness(float p_brightness) {
	p_brightness = MAX(0.0f, p_brightness);
	if (brightness == p_brightness) {
		return;
	}
	brightness = p_brightness;
	if (root) {
		RenderingServer::get_singleton()->canvas_item_set_modulate(root->item, Color(brightness, brightness, brightness, 1.0f));
	}
}

void CanvasPainter::clear() {
	_clear_tree();
	stack.clear();
	parent_item = RID();
	stats = Stats();
}

void CanvasPainter::_free_node(Node *p_node) {
	if (p_node->shared_user) {
		share_users.erase(p_node);
	}
	if (p_node->kind == Node::VIEWPORT && p_node->share_id != 0 && !p_node->shared_user) {
		Node **owner = share_owners.getptr(p_node->share_id);
		if (owner && *owner == p_node) {
			share_owners.erase(p_node->share_id);
		}
	}
	for (Node *child : p_node->children) {
		_free_node(child);
	}
	for (Node *step : p_node->chain) {
		_free_node(step);
	}
	RenderingServer *rs = RenderingServer::get_singleton();
#ifdef HTML_UI_GDEXTENSION
	_capture_release(p_node);
	_set_mip_reader(p_node, false);
#endif
	if (rs && p_node->item.is_valid()) {
		rs->free_rid(p_node->item); // A child item still attached is detached by this; it is freed on its own.
		stats.freed++;
	}
	if (rs && p_node->viewport.is_valid()) {
		rs->free_rid(p_node->viewport);
	}
	if (rs && p_node->anchor.is_valid()) {
		rs->free_rid(p_node->anchor);
	}
	if (rs && p_node->canvas.is_valid()) {
		rs->free_rid(p_node->canvas);
	}
	if (rs && p_node->extra_item.is_valid()) {
		rs->free_rid(p_node->extra_item);
		stats.freed++;
	}
	if (p_node->filter_key != 0) {
		_release_filter_material(p_node);
	} else if (rs && p_node->material.is_valid()) {
		rs->free_rid(p_node->material);
	}
	if (rs && p_node->extra_material.is_valid()) {
		rs->free_rid(p_node->extra_material);
	}
	_free_range(p_node->row_start, p_node->row_count);
	if (p_node->amb) {
		_release_ambient(p_node);
	}
	memdelete(p_node);
}

void CanvasPainter::_clear_tree() {
	if (root) {
		_free_node(root);
		root = nullptr;
		root_group = false;
	}
	ambients.clear();
	for (uint32_t i = 0; i < row_used.size(); i++) {
		row_used[i] = 0;
	}
	row_hint = 0;
	fit_hint.clear();
	rows_used_count = 0;
	chunk_map_valid = false;
	chunk_buckets.clear();
	chunk_to_bucket.clear();
	chunk_to_clip.clear();
	chunk_clips.clear();
	chunk_to_layer.clear();
	chunk_layers.clear();
	non_bucket_chunk_hash.clear();
	_clear_elided();
	last_list_ptr = nullptr;
	last_list_serial = 0;
}

RID CanvasPainter::_new_item(RID p_parent) {
	RenderingServer *rs = RenderingServer::get_singleton();
	RID item = rs->canvas_item_create();
	rs->canvas_item_set_parent(item, p_parent);
	if (default_filter != 0) {
		rs->canvas_item_set_default_texture_filter(item, (RSE::CanvasItemTextureFilter)default_filter);
	}
	if (light_mask != 1) {
		rs->canvas_item_set_light_mask(item, light_mask);
	}
	return item;
}

void CanvasPainter::set_light_mask(int p_mask) {
	if (light_mask == p_mask) {
		return;
	}
	light_mask = p_mask;
	if (root) {
		_apply_light_mask(root);
	}
}

// Gives the items of a node and of everything below it the view's light mask (a canvas item's light mask is its own, not its parent's).
void CanvasPainter::_apply_light_mask(Node *p_node) {
	RenderingServer *rs = RenderingServer::get_singleton();
	p_node->light_mask = light_mask;
	if (p_node->item.is_valid()) {
		rs->canvas_item_set_light_mask(p_node->item, light_mask);
	}
	if (p_node->extra_item.is_valid()) {
		rs->canvas_item_set_light_mask(p_node->extra_item, light_mask);
	}
	if (p_node->anchor.is_valid()) {
		rs->canvas_item_set_light_mask(p_node->anchor, light_mask);
	}
	for (Node *child : p_node->children) {
		_apply_light_mask(child);
	}
	for (Node *step : p_node->chain) {
		_apply_light_mask(step);
	}
}

int CanvasPainter::_count_stale_light_masks(const Node *p_node) const {
	int stale = p_node->light_mask != light_mask ? 1 : 0;
	for (const Node *child : p_node->children) {
		stale += _count_stale_light_masks(child);
	}
	for (const Node *step : p_node->chain) {
		stale += _count_stale_light_masks(step);
	}
	return stale;
}

int CanvasPainter::count_stale_light_masks() const {
	return root ? _count_stale_light_masks(root) : 0;
}

bool CanvasPainter::set_page_material(RID p_material) {
	if (page_material == p_material) {
		return false;
	}
	const bool had = page_material.is_valid();
	page_material = p_material;
	if (!root) {
		return false;
	}
	if (had && p_material.is_valid()) {
		RenderingServer::get_singleton()->canvas_item_set_material(root->extra_item, p_material); // another material: the page stays as it is
		return false;
	}
	// The page becomes (or stops being) the picture of a viewport of its own, so the tree is made again from the display list.
	clear();
	return true;
}

void CanvasPainter::set_page_size(const Size2 &p_size) {
	if (page_size == p_size) {
		return;
	}
	page_size = p_size;
	if (root && root->viewport.is_valid()) {
		_apply_page_viewport();
	}
}

// While the view has a material the page is drawn into a viewport of its own (root->viewport, its canvas root->canvas, the root item in it),
// and the picture is drawn into a canvas group that has the material: what CanvasGroup does, with the group holding only the one item
// that draws the picture (root->anchor), so that what the page needs groups for (rounded clips, filters, masks) is not nested in a group,
// as the layers of the page do. The group is root->extra_item and sits where the root item sits without a material.
void CanvasPainter::_setup_page_viewport(RID p_parent) {
	RenderingServer *rs = RenderingServer::get_singleton();
	root->viewport = rs->viewport_create();
	root->canvas = rs->canvas_create();
	rs->viewport_attach_canvas(root->viewport, root->canvas);
	rs->viewport_set_transparent_background(root->viewport, true);
	rs->viewport_set_keep_back_buffer_alpha(root->viewport, true); // a blend or a backdrop filter inside reads real alpha
	rs->viewport_set_update_mode(root->viewport, RSE::VIEWPORT_UPDATE_WHEN_VISIBLE);
	rs->viewport_set_clear_mode(root->viewport, RSE::VIEWPORT_CLEAR_ALWAYS);
	rs->viewport_set_disable_3d(root->viewport, true);
	rs->viewport_set_active(root->viewport, true);
	if (parent_viewport.is_valid()) {
		rs->viewport_set_parent_viewport(root->viewport, parent_viewport);
	}
	root->item = _new_item(root->canvas);
	root->extra_item = _new_item(p_parent);
	root->anchor = _new_item(root->extra_item);
	rs->canvas_item_set_canvas_group_mode(root->extra_item, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 10.0f, true, 0.0f, false);
	rs->canvas_item_set_material(root->extra_item, page_material);
	root->extra_material = rs->material_create();
	rs->material_set_shader(root->extra_material, get_page_picture_shader());
	rs->canvas_item_set_material(root->anchor, root->extra_material);
	rs->material_set_param(root->extra_material, "picture", rs->viewport_get_texture(root->viewport));
	root->in_viewport = true;
	root->is_group = true;
	page_applied_scale = 0.0f;
	_apply_page_viewport();
	root_group = true;
	stats.created += 2;
}

void CanvasPainter::_apply_page_viewport() {
	const float scale = MAX(render_scale, 0.1f);
	if (page_applied_size == page_size && page_applied_scale == scale) {
		return;
	}
	page_applied_size = page_size;
	page_applied_scale = scale;
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->viewport_set_size(root->viewport, MAX(1, (int)Math::ceil(page_size.x * scale)), MAX(1, (int)Math::ceil(page_size.y * scale)));
	rs->canvas_item_set_transform(root->item, Transform2D(Vector2(scale, 0), Vector2(0, scale), Vector2())); // page coordinates to pixels
	rs->canvas_item_clear(root->anchor);
	rs->canvas_item_add_rect(root->anchor, Rect2(Vector2(), page_size), Color(1, 1, 1, 1));
}

RID CanvasPainter::_viewport_parent() const {
	return root && root->viewport.is_valid() ? root->viewport : parent_viewport; // a picture the page draws is rendered before the page
}

void CanvasPainter::set_texture_filter(int p_filter) {
	if (default_filter == p_filter) {
		return;
	}
	default_filter = p_filter;
	if (root) {
		_apply_filter(root);
	}
}

// Gives the items of a node and of everything below it the page's filter (a run of pixelated images keeps Nearest).
void CanvasPainter::_apply_filter(Node *p_node) {
	RenderingServer *rs = RenderingServer::get_singleton();
	const RSE::CanvasItemTextureFilter filter = (RSE::CanvasItemTextureFilter)default_filter;
	if (p_node->item.is_valid()) {
		rs->canvas_item_set_default_texture_filter(p_node->item, p_node->nearest ? RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST : filter);
	}
	if (p_node->extra_item.is_valid()) {
		rs->canvas_item_set_default_texture_filter(p_node->extra_item, filter);
	}
	if (p_node->anchor.is_valid()) {
		rs->canvas_item_set_default_texture_filter(p_node->anchor, filter);
	}
	for (Node *child : p_node->children) {
		_apply_filter(child);
	}
	for (Node *step : p_node->chain) {
		_apply_filter(step);
	}
}

RID CanvasPainter::_run() {
	if (rows_only) {
		return RID(); // _rewrite_rows(): nothing is drawn, so no item is needed
	}
	Level &lv = stack[stack.size() - 1];
	if (lv.draws_on_item) {
		return lv.item;
	}
	if (!lv.run.is_valid()) {
		lv.run = _new_item(lv.item);
		RenderingServer::get_singleton()->canvas_item_set_material(lv.run, _full_material());
	}
	return lv.run;
}

// A texture of one page (up to 4096 rows, 64 texels wide) grows taller without re-recording anything (task 720, PNT-14): a row's address is
// (page 0, its number), the quads hold the width (4 x width is what marks an op) and the height is only what the engine divides by when it
// turns the address into a UV each frame, so the same texture, now taller, keeps every recorded quad valid. The rows already written stay
// where they are (the bytes are row after row), the new ones are free. False when it takes more than one page (the width changes, and
// with it every quad) or there is no texture yet: the caller records everything again then, as before.
bool CanvasPainter::_grow_in_place(int p_rows) {
	p_rows = MAX(p_rows, 1);
	if (!grow_in_place || !ops_texture.is_valid() || tex_pages != 1 || p_rows > 4096) {
		return false;
	}
	if (p_rows <= tex_rows) {
		return true;
	}
	int rows = tex_rows;
	while (rows < p_rows) {
		rows *= 2;
	}
	rows = MIN(rows, 4096);
	RenderingServer *rs = RenderingServer::get_singleton();
	const int width = 64;
	const int64_t old_bytes = (int64_t)width * tex_rows * 4;
	ops_bytes.resize((int64_t)width * rows * 4);
	memset(ops_bytes.ptrw() + old_bytes, 0, (size_t)((int64_t)width * rows * 4 - old_bytes));
	const uint32_t old_rows = row_used.size();
	row_used.resize((uint32_t)rows);
	for (uint32_t i = old_rows; i < row_used.size(); i++) {
		row_used[i] = 0;
	}
	fit_hint.clear(); // (a run of free rows at the end of the old texture reaches into the new ones)
	tex_rows = rows;
	Ref<Image> img = Image::create_from_data(width, tex_rows, false, Image::FORMAT_RGBA8, ops_bytes);
	rs->texture_replace(ops_texture, rs->texture_2d_create(img)); // the same RID: every material and quad keeps pointing at it
	dirty_rows.clear(); // (the new texture holds every row as it stands)
	stats.grown_in_place++;
	return true;
}

void CanvasPainter::_ensure_capacity(int p_rows) {
	p_rows = MAX(p_rows, 1);
	if (ops_texture.is_valid() && p_rows <= tex_rows * tex_pages) {
		return; // Never shrinks: the item quads hold the texture width, and a smaller one saves little.
	}
	int rows_per_page = 32; // a small page needs a few rows: 8 KB of texture and its copy, not 16 (task 923)
	while (rows_per_page < p_rows && rows_per_page < 4096) {
		rows_per_page *= 2;
	}
	const int pages = (p_rows + rows_per_page - 1) / rows_per_page;
	// A bigger (or first) texture: recreate it. Only called with the tree cleared, since the quads hold which page a row is on.
	RenderingServer *rs = RenderingServer::get_singleton();
	if (ops_texture.is_valid()) {
		rs->free_rid(ops_texture);
	}
	tex_rows = rows_per_page;
	tex_pages = pages;
	const int width = 64 * tex_pages;
	ops_bytes.resize((int64_t)width * tex_rows * 4);
	ops_bytes.fill(0);
	row_used.resize((uint32_t)tex_rows * tex_pages);
	for (uint32_t i = 0; i < row_used.size(); i++) {
		row_used[i] = 0;
	}
	row_hint = 0;
	fit_hint.clear();
	rows_used_count = 0;
	Ref<Image> img = Image::create_from_data(width, tex_rows, false, Image::FORMAT_RGBA8, ops_bytes);
	ops_texture = rs->texture_2d_create(img);
	dirty_rows.clear();
	if (material.is_valid()) {
		rs->material_set_param(material, "ops", ops_texture);
	}
	if (mask_material.is_valid()) {
		rs->material_set_param(mask_material, "ops", ops_texture);
	}
	if (simple_material.is_valid()) {
		rs->material_set_param(simple_material, "ops", ops_texture);
	}
	for (Node *n : ambients) {
		for (RID &m : n->amb->materials) {
			if (m.is_valid()) {
				rs->material_set_param(m, "ops", ops_texture);
			}
		}
	}
}

// First fit over the rows of the texture; -1 when no run of p_count free rows is left. The scan starts where a run of this size (or any
// larger one) can first be: `fit_hint` says, for each size class, that no free run of that many rows or more starts before it. An
// allocation that finds its run raises the hints of its class and the larger ones to where it found it, a request that finds none raises
// them to the end, a free lowers them to the start of the free run it makes (task 720, PNT-23): in a texture with holes a run of 130 rows
// no longer walks past every hole a run of 3 filled.
int CanvasPainter::_alloc_range(int p_count) {
	if (p_count <= 0) {
		return 0;
	}
	const int total = (int)row_used.size();
	const int cls = MIN(p_count, FIT_CLASSES) - 1;
	if (fit_hint.size() != (uint32_t)FIT_CLASSES) {
		fit_hint.resize(FIT_CLASSES);
		for (int c = 0; c < FIT_CLASSES; c++) {
			fit_hint[c] = 0;
		}
	}
	int run = 0;
	int scanned = 0;
	for (int i = fit_hints ? MAX(row_hint, fit_hint[cls]) : row_hint; i < total; i++) {
		scanned++;
		if (row_used[i]) {
			run = 0;
			continue;
		}
		run++;
		if (run == p_count) {
			const int start = i - p_count + 1;
			for (int r = start; r <= i; r++) {
				row_used[r] = 1;
			}
			rows_used_count += p_count;
			while (row_hint < total && row_used[row_hint]) {
				row_hint++;
			}
			for (int c = cls; c < FIT_CLASSES; c++) {
				fit_hint[c] = MAX(fit_hint[c], start);
			}
			stats.row_scans += scanned;
			return start;
		}
	}
	for (int c = cls; c < FIT_CLASSES; c++) {
		fit_hint[c] = total;
	}
	stats.row_scans += scanned;
	return -1;
}

void CanvasPainter::_free_range(int p_start, int p_count) {
	for (int r = p_start; r < p_start + p_count && r < (int)row_used.size(); r++) {
		if (row_used[r]) {
			row_used[r] = 0;
			if (rows_used_count > 0) {
				rows_used_count--;
			}
		}
	}
	if (p_count > 0) {
		row_hint = MIN(row_hint, p_start);
		int run_start = MIN(p_start, (int)row_used.size());
		while (run_start > 0 && !row_used[run_start - 1]) {
			run_start--; // the rows freed may join the free rows before them into a longer run
		}
		for (uint32_t c = 0; c < fit_hint.size(); c++) {
			fit_hint[c] = MIN(fit_hint[c], run_start);
		}
		row_hint = MIN(row_hint, run_start);
	}
}

float *CanvasPainter::_alloc_rows(int p_count, int &r_row) {
	// A two-row op must not straddle a page boundary.
	if (p_count > 1 && (next_row % tex_rows) + p_count > tex_rows) {
		next_row += tex_rows - (next_row % tex_rows);
	}
	if (next_row + p_count > row_limit) {
		ERR_PRINT_ONCE("HtmlView: this page has more to draw than one display list can hold, so part of it is not drawn. Show less at once: hide what is off screen (display: none, or content-visibility: auto on long lists), or split the screen into smaller pages.");
		alloc_failed = true;
		return nullptr;
	}
	r_row = next_row;
	next_row += p_count;
	rows_dirty = true;
	const int width = 64 * tex_pages;
	const int page = r_row / tex_rows;
	const int y = r_row % tex_rows;
	if (!dirty_rows.is_empty() && dirty_rows[dirty_rows.size() - 1].x + dirty_rows[dirty_rows.size() - 1].y == y) {
		dirty_rows[dirty_rows.size() - 1].y += p_count;
	} else {
		dirty_rows.push_back(Vector2i(y, p_count));
	}
	float *base = reinterpret_cast<float *>(ops_bytes.ptrw()) + (size_t)y * width + (size_t)page * 64;
	// Rows are reused across replays: clear the ones handed out.
	for (int r = 0; r < p_count; r++) {
		float *row = base + (size_t)r * width;
		for (int i = 0; i < 64; i++) {
			row[i] = 0.0f;
		}
	}
	return base;
}

// ---- Keys and digests

static _FORCE_INLINE_ uint64_t hmix(uint64_t p_h, uint64_t p_w) {
	p_h = (p_h ^ p_w) * 0x9E3779B97F4A7C15ULL;
	return p_h ^ (p_h >> 32);
}

static uint64_t hbytes(uint64_t p_h, const void *p_data, size_t p_size) {
	const uint8_t *b = static_cast<const uint8_t *>(p_data);
	while (p_size >= 8) {
		uint64_t w = 0;
		memcpy(&w, b, 8);
		p_h = hmix(p_h, w);
		b += 8;
		p_size -= 8;
	}
	if (p_size > 0) {
		uint64_t w = 0;
		memcpy(&w, b, p_size);
		p_h = hmix(p_h, w ^ ((uint64_t)p_size << 56));
	}
	return p_h;
}

static _FORCE_INLINE_ uint64_t hfloat(uint64_t p_h, float p_v) {
	uint32_t bits = 0;
	memcpy(&bits, &p_v, 4);
	return hmix(p_h, bits);
}

static uint64_t hshadow(uint64_t p_h, const Shadow &p_s) {
	p_h = hbytes(p_h, &p_s.color, sizeof(Color));
	p_h = hfloat(p_h, p_s.offset_x);
	p_h = hfloat(p_h, p_s.offset_y);
	p_h = hfloat(p_h, p_s.blur);
	p_h = hfloat(p_h, p_s.spread);
	return hmix(p_h, (p_s.inset ? 1 : 0) | (p_s.current_color ? 2 : 0));
}

static uint64_t hlength(uint64_t p_h, const Length &p_l) {
	p_h = hmix(p_h, (uint64_t)p_l.kind);
	p_h = hfloat(p_h, p_l.px);
	p_h = hfloat(p_h, p_l.percent);
	return hmix(p_h, p_l.calc.is_valid() ? (uint64_t)p_l.calc->get_instance_id() : 0);
}

static uint64_t hgradient(uint64_t p_h, const Gradient &p_g) {
	p_h = hmix(p_h, (uint64_t)p_g.kind | ((uint64_t)p_g.repeating << 8) | ((uint64_t)p_g.to_corner << 16) | ((uint64_t)p_g.radial_circle << 24) | ((uint64_t)p_g.radial_extent << 32));
	p_h = hfloat(p_h, p_g.angle_deg);
	for (int i = 0; i < 2; i++) {
		p_h = hlength(p_h, p_g.radial_size[i]);
		p_h = hlength(p_h, p_g.center[i]);
	}
	for (const ColorStop &cs : p_g.stops) {
		p_h = hbytes(p_h, &cs.color, sizeof(Color));
		p_h = hlength(p_h, cs.position);
		p_h = hmix(p_h, cs.is_hint ? 1 : 0);
	}
	return hmix(p_h, (uint64_t)p_g.stops.size());
}

static _FORCE_INLINE_ void put4(float *p_row, int p_slot, float a, float b, float c, float d) {
	p_row[p_slot * 4 + 0] = a;
	p_row[p_slot * 4 + 1] = b;
	p_row[p_slot * 4 + 2] = c;
	p_row[p_slot * 4 + 3] = d;
}

static _FORCE_INLINE_ void put_color(float *p_row, int p_slot, const Color &p_color) {
	put4(p_row, p_slot, p_color.r, p_color.g, p_color.b, p_color.a);
}

static void put_shape(float *p_row, int p_slot, const RoundedRect &p_shape) {
	const Vector2 hs = p_shape.rect.size * 0.5f;
	const Vector2 c = p_shape.rect.position + hs;
	put4(p_row, p_slot, c.x, c.y, hs.x, hs.y);
	put4(p_row, p_slot + 1, p_shape.radii[0].x, p_shape.radii[0].y, p_shape.radii[1].x, p_shape.radii[1].y);
	put4(p_row, p_slot + 2, p_shape.radii[2].x, p_shape.radii[2].y, p_shape.radii[3].x, p_shape.radii[3].y);
}

// The text decorations drawn on a text fragment: those of the elements around it, the outermost first, then its own element's. None on a
// list marker.
static void _text_decorations(const Box &p_box, const ComputedStyle *p_style, LocalVector<TextDecoration> &r_out) {
	if (!p_style || p_box.pseudo == PSEUDO_ELEMENT_MARKER) {
		return;
	}
	if (p_style->decorations_above.is_valid()) {
		r_out = p_style->decorations_above->items;
	}
	if (p_style->text_decoration_line != 0) {
		r_out.push_back(css_own_decoration(*p_style));
	}
}

// What places a decoration line and gives it its thickness: the font's metrics at the decorating box's size, which is not the fragment's when
// an inline element inside has a size of its own. (The shaped text's are those of the biggest text on its line.)
struct DecorationMetrics {
	float ascent = 0.0f;
	float underline_position = 0.0f;
	float underline_thickness = 0.0f;
	DecorationMetrics(const RID &p_shaped, float p_size) {
		const Glyph *glyphs = TS->shaped_text_get_glyphs(p_shaped);
		const int64_t count = TS->shaped_text_get_glyph_count(p_shaped);
		for (int64_t i = 0; i < count; i++) {
			const RID font = glyphs[i].font_rid;
			if (font.is_valid()) {
				const int64_t size = MAX(1, (int64_t)Math::round(p_size));
				ascent = (float)TS->font_get_ascent(font, size);
				underline_position = (float)TS->font_get_underline_position(font, size);
				underline_thickness = (float)TS->font_get_underline_thickness(font, size);
				return;
			}
		}
		ascent = (float)TS->shaped_text_get_ascent(p_shaped);
		underline_position = (float)TS->shaped_text_get_underline_position(p_shaped);
		underline_thickness = (float)TS->shaped_text_get_underline_thickness(p_shaped);
	}
};

static uint64_t _hash_decorations(uint64_t p_hash, const Box &p_box, const ComputedStyle *p_style) {
	if (!p_style || (p_style->text_decoration_line == 0 && p_style->decorations_above.is_null())) {
		return hmix(p_hash, 0);
	}
	LocalVector<TextDecoration> decorations;
	_text_decorations(p_box, p_style, decorations);
	uint64_t h = hmix(p_hash, decorations.size());
	for (const TextDecoration &d : decorations) {
		h = hmix(h, d.line);
		h = hbytes(h, &d.color, sizeof(Color));
		h = hlength(h, d.thickness);
		h = hlength(h, d.underline_offset);
		h = hmix(h, d.underline_position);
		h = hfloat(h, d.font_size);
	}
	return h;
}

// What stands for the texture the glyphs of a text are in.
static uint64_t text_texture_key(const Glyph &p_glyph, bool p_msdf) {
	return hmix(hmix(0x7E87000ULL, p_glyph.font_rid.get_id()), (uint64_t)p_glyph.font_size | (p_msdf ? (1ULL << 40) : 0));
}

void CanvasPainter::_draw_quad(RID p_item, const Rect2 &p_rect, int p_row, bool p_solid) {
	if (rows_only) {
		return; // the quad is as it was: only the row it addresses has new numbers
	}
	const int page = p_row / tex_rows;
	const int y = p_row % tex_rows;
	// The engine multiplies this source rectangle (pixels) by 1 / texture size to make the UV, and the shader takes that back to pixels:
	// the row's address, QUAD_UV_BASE along (past any texture, so its UV is over 2, where plain draws have theirs in [0, 1]), or as far
	// the other way for a rectangle of the box's plain colour. The texture is only there for its size, so it is the one the glyphs
	// beside the quad are in: boxes and text of the same texture are one draw, across items and views (task 1008).
	const Rect2 src(Vector2((p_solid ? -QUAD_UV_BASE : QUAD_UV_BASE) + page * 64, (float)y), Vector2());
	RenderingServer::get_singleton()->canvas_item_add_texture_rect_region(p_item, p_rect, quad_texture.is_valid() ? quad_texture : get_quad_texture(), src, Color(1, 1, 1, 1));
	if (record_digest) { // not the row: where the data went is the allocator's business
		cur_digest = hmix(hbytes(cur_digest, &p_rect, sizeof(Rect2)), p_solid ? 0x501DULL : 0);
	}
}

// The quads recorded from here on draw with the texture of the first text of the run. One without a text keeps that of the last run.
void CanvasPainter::_find_quad_texture(const Spec &p_spec) {
	quad_key = QUAD_KEY;
	if (!quads_on_text) {
		return;
	}
	for (int i = p_spec.op_begin; i < p_spec.op_end; i++) {
		const PaintOp &op = _op_at(i);
		if (op.type != PAINT_TEXT || op.text_msdf || op.box >= (BoxId)tree->boxes.size()) {
			continue;
		}
		const Box &box = tree->boxes[op.box];
		if (op.text_fragment < 0 || op.text_fragment >= box.text_fragments.size() || !box.text_fragments[op.text_fragment].shaped.is_valid()) {
			continue;
		}
		TextServer *ts = TS.ptr(); // (TS counts a reference each time)
		const RID shaped = box.text_fragments[op.text_fragment].shaped;
		const Glyph *glyphs = ts->shaped_text_get_glyphs(shaped);
		if (ts->shaped_text_get_glyph_count(shaped) <= 0 || !glyphs || !glyphs[0].font_rid.is_valid()) {
			continue;
		}
		const uint64_t serial = FontResolver::get_release_serial();
		if (quad_texture.is_valid() && quad_font == glyphs[0].font_rid && quad_font_size == glyphs[0].font_size && quad_font_serial == serial) {
			quad_key = text_texture_key(glyphs[0], false);
			return;
		}
		const RID texture = ts->font_get_glyph_texture_rid(glyphs[0].font_rid, Vector2i(glyphs[0].font_size, 0), glyphs[0].index);
		if (texture.is_valid()) {
			quad_texture = texture;
			quad_font = glyphs[0].font_rid;
			quad_font_size = glyphs[0].font_size;
			quad_font_serial = serial;
			quad_key = text_texture_key(glyphs[0], false);
			return;
		}
	}
}

// In the commands hash of a box cut into ring and interior that stayed in its run (_draw_run_box()), apart from a hoisted one.
static const uint64_t SPLIT_IN_PLACE = 0x59117ULL;
// And of a box that is only its ring (_box_hollow()): where its strips are depends on the borders' widths and the corners.
static const uint64_t HOLLOW_BOX = 0x4011013ULL;

// A box is drawn on whole device pixels, as Blink does (PixelSnappedIntRect): each edge is rounded to a pixel, the size is the
// difference of the rounded edges. A border one pixel wide then covers exactly one row of pixels wherever the layout put the box
// (a table cell at 10.4 px, a percentage width), instead of half of two rows. Border widths are whole pixels already
// (style_apply.cpp _snap_border_width). Radii keep their size.
void CanvasPainter::_draw_box(const PaintOp &p_op, bool p_snap, const Rect2 *p_interior, bool p_in_place) {
	RoundedRect shape = p_op.shape;
	if (p_snap) {
		shape.rect = snap_box_rect(shape.rect);
	}
	// A box that snaps to nothing draws nothing (its row stays allocated: the ranges were counted from the ops).
	const bool empty = p_snap && (shape.rect.size.x <= 0.0f || shape.rect.size.y <= 0.0f);
	Rect2 strips[4];
	int strip_count = 0;
	if (p_interior) {
		// The interior is a plain rectangle of the run of interiors before this run: the shader draws only the strips around it, and
		// nothing at all (no row) where the box is its interior.
		strip_count = _ring_strips(shape.rect.grow(1.0f), *p_interior, strips);
		if (p_in_place && (strip_count == 0 || empty)) {
			p_interior = nullptr; // no ring: one quad either way
		} else if (strip_count == 0 || empty) {
			return;
		}
	}
	int row = 0;
	float *f = _alloc_rows(1, row);
	ERR_FAIL_NULL(f);
	put_shape(f, 0, shape);
	put4(f, 3, p_op.border_widths[0], p_op.border_widths[1], p_op.border_widths[2], p_op.border_widths[3]);
	put_color(f, 4, p_op.color);
	for (int i = 0; i < 4; i++) {
		put_color(f, 5 + i, p_op.border_colors[i]);
	}
	put4(f, 9, p_op.border_styles[0], p_op.border_styles[1], p_op.border_styles[2], p_op.border_styles[3]);
	put4(f, 15, 0, 0, 0, 0);
	if (p_interior) {
		for (int i = 0; i < strip_count; i++) {
			_draw_quad(_run(), strips[i], row);
			stats.box_quad_area += strips[i].get_area();
		}
		if (p_in_place) {
			_draw_quad(_run(), *p_interior, row, quads_on_text); // the interior stayed in the run
			stats.box_quad_area += p_interior->get_area();
		}
		return;
	}
	const Rect2 quad = empty ? Rect2(shape.rect.position, Vector2()) : shape.rect.grow(1.0f);
	_draw_quad(_run(), quad, row);
	stats.box_quad_area += quad.get_area();
}

// A box of a run is cut into its ring and its interior whether or not the interior is hoisted out of the run (drawn before it, as a plain
// rectangle): which of the two depends on what else the run holds, and a corner drawn by one quad and by a strip can differ by a level
// in its anti-aliasing. So the pixels do not depend on where runs are cut. Inside a layer the box stays one quad, always: nothing is
// hoisted there, and pieces that a transform turns could leave a seam.
void CanvasPainter::_draw_run_box(const Spec &p_spec, int p_i, const PaintOp &p_op) {
	Rect2 inner;
	const bool hoist = hoisted[p_i] != 0;
	const bool split = (hoist || !p_spec.in_layer) && _box_interior(p_op, inner);
	const bool hollow = !split && !p_spec.in_layer && _box_hollow(p_op, inner);
	_draw_box(p_op, true, split || hollow ? &inner : nullptr, split && !hoist);
}

// p_outer without p_hole, as up to four rectangles that share the hole's edges exactly (top, bottom, left, right). The hole is cut to
// p_outer first; with nothing left of it the strip is p_outer itself.
int CanvasPainter::_frame_strips(const Rect2 &p_outer, const Rect2 &p_hole, Rect2 *r_strips) {
	const Rect2 hole = p_hole.intersection(p_outer);
	if (hole.size.x <= 0.0f || hole.size.y <= 0.0f) {
		r_strips[0] = p_outer;
		return 1;
	}
	int n = 0;
	const Vector2 o0 = p_outer.position;
	const Vector2 o1 = p_outer.get_end();
	const Vector2 i0 = hole.position;
	const Vector2 i1 = hole.get_end();
	if (i0.y > o0.y) {
		r_strips[n++] = Rect2(o0.x, o0.y, o1.x - o0.x, i0.y - o0.y);
	}
	if (o1.y > i1.y) {
		r_strips[n++] = Rect2(o0.x, i1.y, o1.x - o0.x, o1.y - i1.y);
	}
	if (i0.x > o0.x) {
		r_strips[n++] = Rect2(o0.x, i0.y, i0.x - o0.x, i1.y - i0.y);
	}
	if (o1.x > i1.x) {
		r_strips[n++] = Rect2(i1.x, i0.y, o1.x - i1.x, i1.y - i0.y);
	}
	return n;
}

// The part of a box that hides its own outer shadow: a pixel there has the box's coverage 1, so the shadow's alpha is exactly 0 and the
// quad's fragment code (33 texel fetches, an exp and two shape distances) runs for nothing. It is the box less its corners' curves
// (where a corner's point lies 0.29 of the radius in from both edges) and four pixels more, which is more than the edge's anti-aliasing
// reaches for any scale the shadow can be seen at. False when it is too small to be worth four more quads.
bool CanvasPainter::_shadow_hole(const RoundedRect &p_box, Rect2 &r_hole) const {
	static const float K = 0.2929f;
	static const float MARGIN = 4.0f;
	static const float MIN_AREA = 1600.0f;
	const Vector2 *rad = p_box.radii; // top left, top right, bottom right, bottom left
	const float left = MARGIN + K * MAX(rad[0].x, rad[3].x);
	const float top = MARGIN + K * MAX(rad[0].y, rad[1].y);
	const float right = MARGIN + K * MAX(rad[1].x, rad[2].x);
	const float bottom = MARGIN + K * MAX(rad[2].y, rad[3].y);
	// A radius longer than the side (a lone large corner's arc runs past the middle) leaves nothing to hide: the same rule, in full.
	const float w = p_box.rect.size.x, h = p_box.rect.size.y;
	for (int i = 0; i < 4; i++) {
		if (rad[i].x > w * 0.5f + 0.01f || rad[i].y > h * 0.5f + 0.01f) {
			return false;
		}
	}
	r_hole = Rect2(p_box.rect.position.x + left, p_box.rect.position.y + top, w - left - right, h - top - bottom);
	return r_hole.size.x > 0.0f && r_hole.size.y > 0.0f && r_hole.get_area() >= MIN_AREA;
}

// The ring of a box: p_outer (the box's quad, a pixel bigger than the box) without p_interior, as up to four rectangles that share the edges of
// the interior exactly. None where the interior is the box itself.
int CanvasPainter::_ring_strips(const Rect2 &p_outer, const Rect2 &p_interior, Rect2 *r_strips) {
	int n = 0;
	if (p_interior.is_equal_approx(p_outer.grow(-1.0f))) {
		return 0; // the interior is the whole box, on whole device pixels: no edge to anti-alias, no ring
	}
	const Vector2 o0 = p_outer.position;
	const Vector2 o1 = p_outer.get_end();
	const Vector2 i0 = p_interior.position;
	const Vector2 i1 = p_interior.get_end();
	if (i0.y > o0.y) {
		r_strips[n++] = Rect2(o0.x, o0.y, o1.x - o0.x, i0.y - o0.y);
	}
	if (o1.y > i1.y) {
		r_strips[n++] = Rect2(o0.x, i1.y, o1.x - o0.x, o1.y - i1.y);
	}
	if (i0.x > o0.x) {
		r_strips[n++] = Rect2(o0.x, i0.y, i0.x - o0.x, i1.y - i0.y);
	}
	if (o1.x > i1.x) {
		r_strips[n++] = Rect2(i1.x, i0.y, o1.x - i1.x, i1.y - i0.y);
	}
	return n;
}

// The rows a mask layer needs: the header and each layer's, which may not straddle a page (so the range has that much slack).
int CanvasPainter::_mask_rows(const MaskSpec &p_mask) const {
	int rows = 1;
	for (const MaskLayerSpec &l : p_mask.layers) {
		rows += _mask_layer_rows(l);
	}
	return rows + rows - 1;
}

int CanvasPainter::_mask_layer_rows(const MaskLayerSpec &p_layer) const {
	switch (p_layer.kind) {
		case MaskLayerSpec::GRADIENT:
			return 2;
		case MaskLayerSpec::IMAGE:
		case MaskLayerSpec::ROUNDED:
			return 1;
		case MaskLayerSpec::POLYGON:
			return p_layer.polygon_index >= 0 && list && p_layer.polygon_index < _polygons().size() ? 1 + ((int)MIN(_polygons()[p_layer.polygon_index].points.size(), 120u) + 29) / 30 : 0;
		default:
			return 0;
	}
}

uint64_t CanvasPainter::_mask_digest(const PaintOp &p_op, const MaskSpec &p_mask) const {
	return hbytes(hfloat(hbytes(0x3A5C1ULL, &p_op.x().transform, sizeof(Transform2D)), p_op.x().opacity), &p_mask.hash, sizeof(uint64_t));
}

// Writes the rows of a mask into the node's range and draws its quad (again): see MASK_LAYER_SHADER_CODE for the layout.
void CanvasPainter::_write_mask(Node *p_node, const MaskSpec &p_mask) {
	RenderingServer *rs = RenderingServer::get_singleton();
	_begin_record(p_node->item, p_node->row_start, p_node->row_count);
	const int n = MIN((int)p_mask.layers.size(), MaskSpec::MAX_LAYERS + 1);
	int needed = 1;
	for (int k = 0; k < n; k++) {
		needed += _mask_layer_rows(p_mask.layers[k]);
	}
	int row = 0;
	float *f = _alloc_rows(needed, row);
	ERR_FAIL_NULL(f);
	const int width = 64 * tex_pages;
	put4(f, 0, (float)n, 0, 0, 0);
	int offset = 1;
	int textures = 0;
	RID slot_texture[MaskSpec::MAX_TEXTURES]; // layers that read the same texture (a packed picture) share a sampler
	for (int k = 0; k < n; k++) {
		const MaskLayerSpec &l = p_mask.layers[k];
		int image_slot = -1;
		if (l.kind == MaskLayerSpec::IMAGE) {
			for (int t = 0; t < textures && image_slot < 0; t++) {
				image_slot = slot_texture[t] == l.texture ? t : -1;
			}
		}
		float *lf = f + (size_t)offset * width;
		int kind = 0;
		int used = 0;
		if (l.kind == MaskLayerSpec::GRADIENT && l.gradient_index >= 0 && l.gradient_index < _gradients().size()) {
			used = 2;
			kind = _write_gradient(lf, _gradients()[l.gradient_index], l.tile, l.clip, l.repeat_flags, Color(0, 0, 0, 0), l.period) ? 1 : 0;
		} else if (l.kind == MaskLayerSpec::IMAGE && (image_slot >= 0 || textures < MaskSpec::MAX_TEXTURES)) {
			used = 1;
			kind = 2;
			put_shape(lf, 0, l.clip);
			put4(lf, 4, l.tile.position.x, l.tile.position.y, l.tile.size.x, l.tile.size.y);
			put4(lf, 5, l.image_size.x, l.image_size.y, l.image_offset.x, l.image_offset.y);
			put4(lf, 6, l.region.position.x, l.region.position.y, l.region.size.x, l.region.size.y);
			put4(lf, 3, l.period.x, l.period.y, 0, 0);
			if (image_slot < 0) {
				image_slot = textures++;
				slot_texture[image_slot] = l.texture;
				rs->material_set_param(p_node->material, vformat("mask_tex%d", image_slot), l.texture);
			}
			put4(lf, 7, (l.repeat_flags & 1) ? 1.0f : 0.0f, (l.repeat_flags & 2) ? 1.0f : 0.0f, (float)image_slot, 0);
			put4(lf, 15, 5, 0, 0, 0);
		} else if (l.kind == MaskLayerSpec::ROUNDED) {
			used = 1;
			kind = 4;
			put_shape(lf, 0, l.clip);
		} else if (l.kind == MaskLayerSpec::POLYGON && l.polygon_index >= 0 && l.polygon_index < _polygons().size()) {
			used = _mask_layer_rows(l);
			kind = 3;
			_write_polygon(lf, _polygons()[l.polygon_index]);
		}
		put4(f, 1 + k, (float)kind, (float)offset, (float)l.composite, l.luminance ? 1.0f : 0.0f);
		offset += used;
	}
	put4(f, 15, 4, 0, 0, 0);
	rs->canvas_item_clear(p_node->item);
	_draw_quad(p_node->item, p_mask.rect, row);
	p_node->material_hash = p_mask.hash;
}

void CanvasPainter::_apply_mask(Node *p_node, const PaintOp &p_push, const MaskSpec &p_mask) {
	_write_mask(p_node, p_mask);
	_end_record(p_node);
	if (record_digest) {
		p_node->digest = _mask_digest(p_push, p_mask);
	}
}

// The rows a clip's mask item needs: one for a rounded shape; a polygon a header and its vertices, which may not straddle a page.
int CanvasPainter::_layer_rows(const Spec &p_spec) const {
	if (p_spec.kind != Node::LAYER) {
		return 0;
	}
	_select_tables(p_spec.op_begin);
	const PaintOp &op = _op_at(p_spec.op_begin);
	return op.x().mask_index >= 0 && op.x().mask_index < _masks().size() ? _mask_rows(_masks()[op.x().mask_index]) : 0;
}

int CanvasPainter::_clip_rows(const PaintOp &p_op) const {
	if (p_op.x().polygon_index < 0 || !list || p_op.x().polygon_index >= _polygons().size()) {
		return 1;
	}
	const int rows = 1 + ((int)_polygons()[p_op.x().polygon_index].points.size() + 29) / 30;
	return rows + rows - 1;
}

void CanvasPainter::_draw_polygon(const PaintOp &p_op) {
	ERR_FAIL_INDEX(p_op.x().polygon_index, _polygons().size());
	const PolygonSpec &poly = _polygons()[p_op.x().polygon_index];
	const int rows = 1 + ((int)MIN(poly.points.size(), 120u) + 29) / 30;
	int row = 0;
	float *f = _alloc_rows(rows, row);
	ERR_FAIL_NULL(f);
	_write_polygon(f, poly);
	_draw_quad(_run(), poly.bounds.grow(1.0f), row);
}

// The rows of a polygon at f: the header, then 30 vertices to a row (see POLYGON_SHADER_CODE).
void CanvasPainter::_write_polygon(float *f, const PolygonSpec &p_poly) {
	const int n = MIN((int)p_poly.points.size(), 120);
	const int width = 64 * tex_pages;
	put4(f, 0, (float)n, p_poly.evenodd ? 1.0f : 0.0f, 0, 0);
	put4(f, 15, 3, 0, 0, 0);
	for (int i = 0; i < n; i++) {
		float *r = f + (size_t)(1 + i / 30) * width;
		const int k = i % 30;
		float *slot = r + (k / 2) * 4 + (k % 2) * 2;
		slot[0] = p_poly.points[i].x;
		slot[1] = p_poly.points[i].y;
	}
}

void CanvasPainter::_draw_shadow(const PaintOp &p_op) {
	const Shadow &sh = p_op.x().shadow;
	if (sh.color.a <= 0.0f) {
		return;
	}
	int row = 0;
	float *f = _alloc_rows(1, row);
	ERR_FAIL_NULL(f);
	const float sigma = MAX(sh.blur, 0.0f) * 0.5f;
	// The box that casts it is on whole pixels (the shadow is that box moved by its offset, which may be a fraction).
	RoundedRect box = p_op.shape;
	box.rect = snap_box_rect(box.rect);
	if (box.rect.size.x <= 0.0f || box.rect.size.y <= 0.0f) {
		return;
	}
	RoundedRect caster;
	Rect2 quad;
	if (!sh.inset) {
		// The shadow of the border box: moved by the offset, grown by the spread (corners grow with it unless square).
		caster.rect = Rect2(box.rect.position + Vector2(sh.offset_x, sh.offset_y), box.rect.size).grow(sh.spread);
		for (int i = 0; i < 4; i++) {
			const Vector2 r = box.radii[i];
			caster.radii[i] = Vector2((r.x > 0 && r.y > 0) ? MAX(r.x + sh.spread, 0.0f) : 0.0f, (r.x > 0 && r.y > 0) ? MAX(r.y + sh.spread, 0.0f) : 0.0f);
		}
		quad = caster.rect.grow(3.0f * sigma + 1.0f);
	} else {
		// The hole the light shines through: the padding box moved by the offset and SHRUNK by the spread.
		caster.rect = Rect2(box.rect.position + Vector2(sh.offset_x, sh.offset_y), box.rect.size).grow(-sh.spread);
		for (int i = 0; i < 4; i++) {
			const Vector2 r = box.radii[i];
			caster.radii[i] = Vector2(MAX(r.x - sh.spread, 0.0f), MAX(r.y - sh.spread, 0.0f));
		}
		quad = box.rect.grow(1.0f);
	}
	put_shape(f, 0, caster);
	put_color(f, 3, sh.color);
	put4(f, 4, sigma, sh.inset ? 1.0f : 0.0f, 0, 0);
	put_shape(f, 5, box);
	put4(f, 15, 1, 0, 0, 0);
	Rect2 hole;
	if (!sh.inset && shadow_rings && _shadow_hole(box, hole)) {
		// The box hides the middle of its own shadow: only the frame around it is drawn.
		Rect2 strips[4];
		const int n = _frame_strips(quad, hole, strips);
		for (int i = 0; i < n; i++) {
			if (!rows_only) {
				stats.shadow_quad_area += strips[i].get_area();
			}
			_draw_quad(_run(), strips[i], row);
		}
		return;
	}
	if (!rows_only) {
		stats.shadow_quad_area += quad.get_area();
	}
	_draw_quad(_run(), quad, row);
}

struct ResolvedStop {
	Color color;
	float pos = 0.0f;
};

// Fills in omitted stop positions (CSS Images 3 "color stop fixup") and makes them non-decreasing. Colour hints are dropped
// (the transition is linear instead of biased).
static void resolve_stops(const Gradient &p_gradient, float p_reference, bool p_conic, LocalVector<ResolvedStop> &r_stops) {
	LocalVector<bool> has_pos;
	for (const ColorStop &cs : p_gradient.stops) {
		if (cs.is_hint) {
			continue;
		}
		ResolvedStop rs;
		rs.color = cs.color;
		const bool specified = cs.position.kind != Length::AUTO;
		if (specified) {
			if (p_conic) {
				rs.pos = cs.position.px / 360.0f + cs.position.percent / 100.0f;
			} else {
				rs.pos = (p_reference > 0.0f ? cs.position.px / p_reference : 0.0f) + cs.position.percent / 100.0f;
			}
		}
		r_stops.push_back(rs);
		has_pos.push_back(specified);
	}
	const int n = r_stops.size();
	if (n == 0) {
		return;
	}
	if (!has_pos[0]) {
		r_stops[0].pos = 0.0f;
		has_pos[0] = true;
	}
	if (!has_pos[n - 1]) {
		r_stops[n - 1].pos = MAX(1.0f, r_stops[0].pos);
		has_pos[n - 1] = true;
	}
	float last = r_stops[0].pos;
	for (int i = 1; i < n; i++) {
		if (has_pos[i]) {
			r_stops[i].pos = MAX(r_stops[i].pos, last);
			last = r_stops[i].pos;
		}
	}
	int i = 1;
	while (i < n) {
		if (has_pos[i]) {
			i++;
			continue;
		}
		int j = i;
		while (j < n && !has_pos[j]) {
			j++;
		}
		const float a = r_stops[i - 1].pos;
		const float b = r_stops[j].pos;
		for (int k = i; k < j; k++) {
			r_stops[k].pos = a + (b - a) * (float)(k - i + 1) / (float)(j - i + 1);
		}
		i = j;
	}
}

// The geometry of a gradient laid over a box of `size`: what draw_gradient() reads (params), the length its stop positions in px are
// relative to, and the kind (0 linear, 1 radial, 2 conic). Shared by the shader's rows and the CPU rasteriser.
static void gradient_geometry(const Gradient &g, const Vector2 &size, float *params, float &reference, int &kind) {
	for (int i = 0; i < 4; i++) {
		params[i] = 0.0f;
	}
	reference = 1.0f;
	kind = 0;
	if (g.kind == Gradient::LINEAR) {
		float angle = Math::deg_to_rad(g.angle_deg);
		if (g.to_corner != 0) {
			// `to <corner>`: the angle whose 50% line passes through the two other corners (CSS Images 3 section 3.1.1).
			const float base = Math::atan2(size.y, size.x);
			const bool top = g.to_corner & 1, right = g.to_corner & 2, bottom = g.to_corner & 4, left = g.to_corner & 8;
			if (top && right) {
				angle = base;
			} else if (bottom && right) {
				angle = (float)Math::PI - base;
			} else if (bottom && left) {
				angle = (float)Math::PI + base;
			} else if (top && left) {
				angle = -base;
			} else if (top) {
				angle = 0.0f;
			} else if (right) {
				angle = (float)Math::PI * 0.5f;
			} else if (bottom) {
				angle = (float)Math::PI;
			} else {
				angle = (float)Math::PI * 1.5f;
			}
		}
		const Vector2 dir(Math::sin(angle), -Math::cos(angle));
		const float len = Math::abs(size.x * dir.x) + Math::abs(size.y * dir.y);
		params[0] = dir.x;
		params[1] = dir.y;
		params[2] = len;
		reference = len;
		kind = 0;
	} else if (g.kind == Gradient::RADIAL) {
		const float cx = g.center[0].resolve(size.x);
		const float cy = g.center[1].resolve(size.y);
		float rx, ry;
		if (g.radial_size[0].kind != Length::AUTO) {
			rx = g.radial_size[0].resolve(size.x);
			ry = g.radial_circle || g.radial_size[1].kind == Length::AUTO ? rx : g.radial_size[1].resolve(size.y);
		} else {
			const float dl = cx, dr = size.x - cx, dt = cy, db = size.y - cy;
			const float cs_x = MIN(Math::abs(dl), Math::abs(dr)), cs_y = MIN(Math::abs(dt), Math::abs(db));
			const float fs_x = MAX(Math::abs(dl), Math::abs(dr)), fs_y = MAX(Math::abs(dt), Math::abs(db));
			switch (g.radial_extent) {
				case 0:
					rx = g.radial_circle ? MIN(cs_x, cs_y) : cs_x;
					ry = g.radial_circle ? rx : cs_y;
					break;
				case 1:
					if (g.radial_circle) {
						rx = ry = Math::sqrt(cs_x * cs_x + cs_y * cs_y);
					} else {
						rx = cs_x * (float)Math::SQRT2;
						ry = cs_y * (float)Math::SQRT2;
					}
					break;
				case 2:
					rx = g.radial_circle ? MAX(fs_x, fs_y) : fs_x;
					ry = g.radial_circle ? rx : fs_y;
					break;
				default:
					if (g.radial_circle) {
						rx = ry = Math::sqrt(fs_x * fs_x + fs_y * fs_y);
					} else {
						rx = fs_x * (float)Math::SQRT2;
						ry = fs_y * (float)Math::SQRT2;
					}
					break;
			}
		}
		params[0] = cx;
		params[1] = cy;
		params[2] = MAX(rx, 0.001f);
		params[3] = MAX(ry, 0.001f);
		reference = params[2];
		kind = 1;
	} else {
		params[0] = g.center[0].resolve(size.x);
		params[1] = g.center[1].resolve(size.y);
		params[2] = Math::deg_to_rad(g.angle_deg);
		reference = 1.0f;
		kind = 2;
	}
}

// Fills the two rows of a gradient at f (its data, then the colours of its stops) for one tile. False when there is nothing to draw.
// p_underlay: a colour under the gradient inside the same coverage (a rounded box's background colour; alpha 0 for none).
bool CanvasPainter::_write_gradient(float *f, const Gradient &g, const Rect2 &tile, const RoundedRect &p_shape, uint8_t p_repeat_flags, const Color &p_underlay, const Vector2 &p_period) {
	if (tile.size.x <= 0.0f || tile.size.y <= 0.0f || g.stops.size() < 1) {
		return false;
	}
	const int width = 64 * tex_pages;

	float params[4] = {};
	float reference = 0.0f;
	int kind = 0;
	gradient_geometry(g, tile.size, params, reference, kind);

	LocalVector<ResolvedStop> stops;
	resolve_stops(g, reference, g.kind == Gradient::CONIC, stops);
	if (stops.is_empty()) {
		return false;
	}
	const int n = MIN((int)stops.size(), 16);
	// Too many stops: keep the first 15 and the last.
	if ((int)stops.size() > 16) {
		stops[15] = stops[stops.size() - 1];
	}

	put_shape(f, 0, p_shape);
	put4(f, 3, (float)kind, g.repeating ? 1.0f : 0.0f, (float)n, p_underlay.a);
	put4(f, 4, tile.position.x, tile.position.y, tile.size.x, tile.size.y);
	put4(f, 5, params[0], params[1], params[2], params[3]);
	put4(f, 6, (p_repeat_flags & 1) ? 1.0f : 0.0f, (p_repeat_flags & 2) ? 1.0f : 0.0f, stops[0].pos, stops[n - 1].pos);
	float positions[16] = {};
	for (int i = 0; i < n; i++) {
		positions[i] = stops[i].pos;
	}
	for (int i = 0; i < 4; i++) {
		put4(f, 7 + i, positions[i * 4], positions[i * 4 + 1], positions[i * 4 + 2], positions[i * 4 + 3]);
	}
	put4(f, 11, p_period.x, p_period.y, 0, 0);
	put4(f, 15, 2, p_underlay.r, p_underlay.g, p_underlay.b);
	float *colors = f + width;
	for (int i = 0; i < n; i++) {
		put_color(colors, i, stops[i].color);
	}
	return true;
}

// The gradient as a picture, on the CPU, the way draw_gradient() colours it (p_size is the box it is laid over, p_px the picture's size;
// a pixel is the colour at its centre). For the places that cut a gradient up (a sliced mask-border), which the shader cannot.
Ref<Image> html_ui_rasterise_gradient(const Gradient &p_gradient, const Vector2 &p_size, const Vector2i &p_px) {
	if (p_size.x <= 0.0f || p_size.y <= 0.0f || p_px.x <= 0 || p_px.y <= 0 || p_gradient.stops.is_empty()) {
		return Ref<Image>();
	}
	float params[4] = {};
	float reference = 0.0f;
	int kind = 0;
	gradient_geometry(p_gradient, p_size, params, reference, kind);
	LocalVector<ResolvedStop> stops;
	resolve_stops(p_gradient, reference, p_gradient.kind == Gradient::CONIC, stops);
	if (stops.is_empty()) {
		return Ref<Image>();
	}
	const int n = stops.size();
	Vector<uint8_t> data;
	data.resize(p_px.x * p_px.y * 4);
	uint8_t *w = data.ptrw();
	for (int y = 0; y < p_px.y; y++) {
		for (int x = 0; x < p_px.x; x++) {
			const Vector2 lp((x + 0.5f) / p_px.x * p_size.x, (y + 0.5f) / p_px.y * p_size.y);
			float t = 0.0f;
			if (kind == 0) {
				t = (lp - p_size * 0.5f).dot(Vector2(params[0], params[1])) / MAX(params[2], 0.0001f) + 0.5f;
			} else if (kind == 1) {
				t = ((lp - Vector2(params[0], params[1])) / Vector2(MAX(params[2], 0.0001f), MAX(params[3], 0.0001f))).length();
			} else {
				const float ang = Math::atan2(lp.x - params[0], -(lp.y - params[1]));
				t = (ang - params[2]) / (float)Math::TAU;
				t = t - Math::floor(t);
			}
			if (p_gradient.repeating) {
				const float span = MAX(stops[n - 1].pos - stops[0].pos, 0.000001f);
				t = stops[0].pos + Math::fposmod(t - stops[0].pos, span);
			}
			Color c = stops[0].color;
			if (t > stops[0].pos) {
				c = stops[n - 1].color;
				for (int i = 1; i < n; i++) {
					if (t <= stops[i].pos) {
						const float p0 = stops[i - 1].pos, p1 = stops[i].pos;
						const float k = (p1 - p0) <= 0.000001f ? 1.0f : (t - p0) / (p1 - p0);
						const Color a = stops[i - 1].color, b = stops[i].color;
						const Color pa(a.r * a.a, a.g * a.a, a.b * a.a, a.a), pb(b.r * b.a, b.g * b.a, b.b * b.a, b.a);
						const Color m = pa.lerp(pb, k);
						c = m.a <= 0.0f ? Color(0, 0, 0, 0) : Color(m.r / m.a, m.g / m.a, m.b / m.a, m.a);
						break;
					}
				}
			}
			uint8_t *px = w + (y * p_px.x + x) * 4;
			px[0] = (uint8_t)CLAMP((int)Math::round(c.r * 255.0f), 0, 255);
			px[1] = (uint8_t)CLAMP((int)Math::round(c.g * 255.0f), 0, 255);
			px[2] = (uint8_t)CLAMP((int)Math::round(c.b * 255.0f), 0, 255);
			px[3] = (uint8_t)CLAMP((int)Math::round(c.a * 255.0f), 0, 255);
		}
	}
	return Image::create_from_data(p_px.x, p_px.y, false, Image::FORMAT_RGBA8, data);
}

void CanvasPainter::_draw_gradient(const PaintOp &p_op) {
	ERR_FAIL_INDEX(p_op.gradient_index, _gradients().size());
	const Gradient &g = _gradients()[p_op.gradient_index];
	if (p_op.src_rect.size.x <= 0.0f || p_op.src_rect.size.y <= 0.0f || g.stops.size() < 1) {
		return;
	}
	int row = 0;
	float *f = _alloc_rows(2, row);
	ERR_FAIL_NULL(f);
	// The shape the gradient is clipped to is a box: on whole pixels like the box's own background, or the edge of a fractionally placed
	// box shows as half a pixel of the gradient (the tile itself is placed on pixels by the builder).
	RoundedRect shape = p_op.shape;
	shape.rect = snap_box_rect(shape.rect);
	if (shape.rect.size.x <= 0.0f || shape.rect.size.y <= 0.0f) {
		return;
	}
	if (_write_gradient(f, g, p_op.src_rect, shape, p_op.repeat_flags, p_op.color)) {
		_draw_quad(_run(), shape.rect.grow(1.0f), row);
	}
}

void CanvasPainter::_draw_image(const PaintOp &p_op) {
	if (!p_op.texture.is_valid()) {
		return;
	}
	// A silhouette (the shadow of a filtered <img>, task 548) tells the shader by a negative alpha: it draws the texture's alpha in the
	// colour's rgb and (the sign dropped) alpha, whatever colours the texture has. The item's own modulate is positive, so the sign stays.
	Color color = p_op.color;
	if (p_op.silhouette) {
		color.a = -color.a;
	}
	RenderingServer::get_singleton()->canvas_item_add_texture_rect_region(_run(), p_op.shape.rect, p_op.texture, p_op.src_rect, color, false, p_op.clip_uv);
	if (record_digest) {
		cur_digest = hbytes(hmix(cur_digest, p_op.texture.get_id()), &p_op.shape.rect, sizeof(Rect2));
		cur_digest = hmix(hbytes(hbytes(cur_digest, &p_op.src_rect, sizeof(Rect2)), &color, sizeof(Color)), p_op.clip_uv ? 1 : 0);
	}
}

// HtmlElement.on_draw()'s box is a StyleBox whose script may draw something else each time: queue_draw() raises its serial, which the hash
// of the op and the digest of what it drew take in. 0 for any other StyleBox.
static uint64_t _element_draw_serial(const StyleBox *p_box) {
	const HtmlElementDraw *draw = Object::cast_to<HtmlElementDraw>(p_box);
	return draw ? draw->get_serial() : 0;
}

void CanvasPainter::_draw_stylebox(const PaintOp &p_op) {
	if (!list || p_op.resource_index < 0 || p_op.resource_index >= _styleboxes().size() || _styleboxes()[p_op.resource_index].is_null()) {
		return;
	}
	_styleboxes()[p_op.resource_index]->draw(_run(), p_op.shape.rect);
	if (record_digest) {
		cur_digest = hbytes(hmix(hmix(cur_digest, (uint64_t)_styleboxes()[p_op.resource_index]->get_instance_id()), html_ui_stylebox_serial() + _element_draw_serial(_styleboxes()[p_op.resource_index].ptr())), &p_op.shape.rect, sizeof(Rect2));
	}
}

// Gives a -godot-material layer's own RenderingServer material the uniforms of the material resource, then the ones CSS and script
// set. Uniforms an earlier replay set that are gone now go back to the shader's default.
void CanvasPainter::_apply_material(Node *p_node, const MaterialSpec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!p_node->material.is_valid() || p_spec.material.is_null() || p_spec.material->get_shader().is_null()) {
		return;
	}
	HashMap<StringName, Variant> values;
	List<PropertyInfo> uniforms;
	p_spec.material->get_shader()->get_shader_uniform_list(&uniforms);
	for (const PropertyInfo &pi : uniforms) {
		const StringName name = pi.name;
		const Variant v = p_spec.material->get_shader_parameter(name);
		if (v.get_type() != Variant::NIL) {
			values[name] = v;
		}
	}
	for (const ShaderParam &sp : p_spec.params) {
		values[sp.name] = sp.value;
	}
	for (const StringName &old : p_node->material_params) {
		if (!values.has(old)) {
			rs->material_set_param(p_node->material, old, Variant());
		}
	}
	p_node->material_params.clear();
	for (const KeyValue<StringName, Variant> &kv : values) {
		Variant v = kv.value;
		if (v.get_type() == Variant::OBJECT) {
			Ref<Resource> res = v;
			v = res.is_valid() ? Variant(res->get_rid()) : Variant();
		}
		rs->material_set_param(p_node->material, kv.key, v);
		p_node->material_params.push_back(kv.key);
	}
	p_node->material_hash = p_spec.params_hash;
}

// The variance (px^2) of each mip level of the back buffer, which the engine blurs as it makes it (each level adds the blur of the engine's
// 13-tap downsample, about 1.8 of its own texels, so the deviation roughly doubles per level). Measured by blur_table/probe.gd, the way the
// painter reads a level (textureLod through a linear sampler, so the bilinear upsample is in the number): a hard edge is drawn and the variance of its
// slope read back, on the compute path (Forward+) and on the raster path (Mobile and Compatibility, which agree to 0.5%; their kernel is lighter).
// The last two levels are the level before times four: the picture is not wide enough to show the slope of a Gaussian of 120 px.
// Before task 749 the table held numbers that were 5% to 20% off at levels 1 to 5 (Mobile and Compatibility: 3.0 and 13.2 where the levels are 2.5
// and 11.5), so the taps blurred by the wrong rest: a 4 px blur drew 3.6 px and a 32 px blur 29 px on those two, 3.8 and 31.4 on Forward+.
static PackedFloat32Array _filter_lod_variances() {
	static const float compute_path[8] = { 0.0f, 11.4f, 58.5f, 243.7f, 974.0f, 3897.0f, 15590.0f, 62350.0f };
	static const float raster_path[8] = { 0.0f, 2.5f, 11.5f, 47.6f, 190.0f, 759.0f, 3039.0f, 12146.0f };
	static const bool mobile = RenderingServer::get_singleton() && RenderingServer::get_singleton()->get_current_rendering_method() != "forward_plus";
	static const PackedFloat32Array cached = [&]() {
		const float *src = mobile ? raster_path : compute_path;
		PackedFloat32Array a;
		a.resize(8);
		for (int i = 0; i < 8; i++) {
			a.write[i] = src[i];
		}
		return a;
	}();
	return cached; // (shared: a material is given the same eight numbers by every filter, so the array is made once)
}

static void apply_filter_uniforms(RenderingServer *rs, const RID &m, const FilterSpec &p_spec, CanvasPainter::FilterSent *p_sent = nullptr, int *r_calls = nullptr) {
	uint64_t parts[CanvasPainter::FilterSent::PARTS];
	parts[0] = hbytes(0xF117E7ULL, &p_spec.rect.size, sizeof(Vector2));
	parts[1] = hfloat(0xF117E8ULL, p_spec.sigma);
	parts[2] = hmix(hmix(0xF117E9ULL, (uint64_t)p_spec.pre_count), (uint64_t)p_spec.post_count);
	parts[3] = hbytes(0xF117EAULL, p_spec.stages, sizeof(p_spec.stages));
	parts[4] = hbytes(hbytes(hmix(0xF117EBULL, (uint64_t)p_spec.shadow_count), p_spec.shadow_params, sizeof(p_spec.shadow_params)), p_spec.shadow_color, sizeof(p_spec.shadow_color));
	parts[5] = hbytes(hmix(0xF117ECULL, (uint64_t)p_spec.op_count), p_spec.ops, sizeof(p_spec.ops));
	parts[6] = hfloat(hbytes(hbytes(hbytes(0xF117EDULL, p_spec.radii, sizeof(p_spec.radii)), p_spec.clip_rect, sizeof(p_spec.clip_rect)), p_spec.clip_radii, sizeof(p_spec.clip_radii)), p_spec.strength);
	for (int i = 0; i < CanvasPainter::FilterSent::PARTS; i++) {
		parts[i] |= 1ULL; // (never 0, which says "not sent")
	}
	const bool fresh = !p_sent || p_sent->material != m;
	auto changed = [&](int p_part) {
		return fresh || p_sent->parts[p_part] != parts[p_part];
	};
	int calls = 0;
	if (changed(0)) {
		rs->material_set_param(m, "rect_size", p_spec.rect.size);
		calls++;
	}
	if (changed(1)) {
		rs->material_set_param(m, "sigma", p_spec.sigma);
		calls++;
	}
	if (changed(2)) {
		rs->material_set_param(m, "pre_count", p_spec.pre_count);
		rs->material_set_param(m, "post_count", p_spec.post_count);
		calls += 2;
	}
	if (changed(3)) {
		PackedFloat32Array stages;
		stages.resize(FilterSpec::MAX_STAGES * 5 * 4);
		for (int i = 0; i < stages.size(); i++) {
			stages.write[i] = p_spec.stages[i];
		}
		rs->material_set_param(m, "stages", stages);
		calls++;
	}
	if (changed(4)) {
		rs->material_set_param(m, "shadow_count", p_spec.shadow_count);
		PackedFloat32Array params;
		PackedFloat32Array colors;
		params.resize(FilterSpec::MAX_SHADOWS * 4);
		colors.resize(FilterSpec::MAX_SHADOWS * 4);
		for (int i = 0; i < FilterSpec::MAX_SHADOWS; i++) {
			for (int k = 0; k < 4; k++) {
				params.write[i * 4 + k] = p_spec.shadow_params[i][k];
			}
			colors.write[i * 4 + 0] = p_spec.shadow_color[i].r;
			colors.write[i * 4 + 1] = p_spec.shadow_color[i].g;
			colors.write[i * 4 + 2] = p_spec.shadow_color[i].b;
			colors.write[i * 4 + 3] = p_spec.shadow_color[i].a;
		}
		rs->material_set_param(m, "shadow_params", params);
		rs->material_set_param(m, "shadow_color", colors);
		calls += 3;
	}
	if (changed(5)) {
		rs->material_set_param(m, "op_count", p_spec.op_count);
		PackedFloat32Array ops;
		ops.resize(FilterSpec::MAX_OPS);
		for (int i = 0; i < FilterSpec::MAX_OPS; i++) {
			ops.write[i] = (float)p_spec.ops[i];
		}
		rs->material_set_param(m, "fops", ops);
		calls += 2;
	}
	if (changed(6)) {
		rs->material_set_param(m, "radii", Vector4(p_spec.radii[0], p_spec.radii[1], p_spec.radii[2], p_spec.radii[3]));
		rs->material_set_param(m, "strength", p_spec.strength);
		rs->material_set_param(m, "clip_box", Vector4(p_spec.clip_rect[0], p_spec.clip_rect[1], p_spec.clip_rect[2], p_spec.clip_rect[3]));
		rs->material_set_param(m, "clip_rad", Vector4(p_spec.clip_radii[0], p_spec.clip_radii[1], p_spec.clip_radii[2], p_spec.clip_radii[3]));
		calls += 4;
	}
	if (fresh) {
		rs->material_set_param(m, "lod_var", _filter_lod_variances());
		calls++;
	}
	if (p_sent) {
		p_sent->material = m;
		for (int i = 0; i < CanvasPainter::FilterSent::PARTS; i++) {
			p_sent->parts[i] = parts[i];
		}
	}
	if (r_calls) {
		*r_calls += calls;
	}
}

// A filter layer's material is the pool's: made with the first layer that needs these uniforms, kept while any layer holds it.
void CanvasPainter::_acquire_filter_material(Node *p_node, const FilterSpec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	const uint64_t key = html_ui_filter_material_key(p_spec) | 1ULL; // never 0, which says "no pooled material"
	if (p_node->filter_key == key && p_node->material.is_valid()) {
		return;
	}
	if (p_node->filter_key != 0) {
		_release_filter_material(p_node);
	}
	HashMap<uint64_t, PooledFilter>::Iterator it = filter_pool.find(key);
	if (it == filter_pool.end()) {
		PooledFilter pooled;
		pooled.material = rs->material_create();
		rs->material_set_shader(pooled.material, get_filter_shader(false));
		apply_filter_uniforms(rs, pooled.material, p_spec, nullptr, &stats.filter_params_set);
		it = filter_pool.insert(key, pooled);
	}
	it->value.refs++;
	p_node->material = it->value.material;
	p_node->filter_key = key;
	rs->canvas_item_set_material(p_node->item, p_node->material);
}

void CanvasPainter::_release_filter_material(Node *p_node) {
	HashMap<uint64_t, PooledFilter>::Iterator it = filter_pool.find(p_node->filter_key);
	if (it != filter_pool.end() && --it->value.refs <= 0) {
		RenderingServer *rs = RenderingServer::get_singleton();
		if (rs) {
			rs->free_rid(it->value.material);
		}
		filter_pool.remove(it);
	}
	p_node->material = RID();
	p_node->filter_key = 0;
}

void CanvasPainter::_apply_filter(Node *p_node, const FilterSpec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (p_node->kind == Node::LAYER && !p_spec.backdrop && (p_node->filter_key != 0 || !p_node->material.is_valid())) {
		// A filter layer's own group: its material is the pool's, changed for the one of its new uniforms when they change (the other
		// layers keep theirs).
		_acquire_filter_material(p_node, p_spec);
	} else if (p_node->material.is_valid()) {
		apply_filter_uniforms(rs, p_node->material, p_spec, &p_node->filter_sent, &stats.filter_params_set);
	} else {
		return;
	}
	const RID target = p_spec.backdrop ? p_node->extra_item : p_node->item;
	rs->canvas_item_clear(target);
	rs->canvas_item_add_rect(target, p_spec.rect, Color(1, 1, 1, 1));
#ifdef HTML_UI_GDEXTENSION
	// (A backdrop filter's material is itself such a reader, and the engine binds the levels for it.)
	_set_mip_reader(p_node, !p_spec.backdrop && p_spec.mipmaps);
#endif
	if (p_spec.backdrop) {
		// The filter reads the back buffer at its element's pixels and as far around them as its blur reaches: only that is copied (and
		// blurred into mip levels) instead of the whole render target.
		float total2 = p_spec.sigma * p_spec.sigma;
		float shift = 0.0f;
		for (int i = 0; i < p_spec.shadow_count; i++) {
			total2 += p_spec.shadow_params[i][2] * p_spec.shadow_params[i][2];
			shift += MAX(Math::abs(p_spec.shadow_params[i][0]), Math::abs(p_spec.shadow_params[i][1]));
		}
		_set_copy_rect(p_node, p_spec.rect, 6.0f + MIN(6.0f * Math::sqrt(total2), 400.0f) + shift);
	}
	if (!p_spec.backdrop) {
		// A filter group without a blur reads the picture only at the pixel itself and at its drop-shadows' offsets (one tap each, a
		// shadow of a shadow at the sum of both), so the engine can draw a row of them in one pass, as it does plain opacity groups
		// (canvas group runs): the reach says how far past the group's content that is. A blur has a kernel of its own (and mip
		// levels) and keeps its group to itself. One more pixel for the linear filter.
		float total2 = p_spec.sigma * p_spec.sigma;
		float dx = 0.0f;
		float dy = 0.0f;
		for (int i = 0; i < p_spec.shadow_count; i++) {
			total2 += p_spec.shadow_params[i][2] * p_spec.shadow_params[i][2];
			dx += Math::abs(p_spec.shadow_params[i][0]);
			dy += Math::abs(p_spec.shadow_params[i][1]);
		}
		rs->canvas_item_set_canvas_group_sample_reach(p_node->item, total2 <= 0.0f && !p_spec.mipmaps ? MAX(dx, dy) + 1.0f : -1.0f);
	}
	p_node->material_hash = p_spec.hash;
}

// The outline of a glyph as closed polylines in px (y down, from the glyph's origin): the font's own contours, with the curves
// flattened. Empty for a font with no outlines (a bitmap font). A stroke drawn along them has miter joins, as Chrome's text stroke does.
static void glyph_outline_polylines(const RID &p_font, int p_size, int64_t p_index, Vector<PackedVector2Array> &r_out) {
	const Dictionary contours = TS->font_get_glyph_contours(p_font, p_size, p_index);
	if (!contours.has("points") || !contours.has("contours")) {
		return;
	}
	const PackedVector3Array points = contours["points"];
	const PackedInt32Array ends = contours["contours"];
	int begin = 0;
	for (int c = 0; c < ends.size(); c++) {
		const int end = ends[c];
		const int n = end - begin + 1;
		if (n < 2 || end >= points.size()) {
			begin = end + 1;
			continue;
		}
		auto at = [&](int i) { return Vector2(points[begin + i % n].x, points[begin + i % n].y); };
		auto tag = [&](int i) { return (int)points[begin + i % n].z & 3; }; // 1 on the curve, 0 a conic control, 2 a cubic control
		// Start on a point of the curve: the first, else the last, else the middle of the two controls round the seam. The walk then
		// covers the points after the start up to the one before it again.
		Vector2 start;
		int first = 0;
		int count = 0;
		if (tag(0) == 1) {
			start = at(0);
			first = 1;
			count = n - 1;
		} else if (tag(n - 1) == 1) {
			start = at(n - 1);
			first = 0;
			count = n - 1;
		} else {
			start = (at(0) + at(n - 1)) * 0.5f;
			first = 0;
			count = n;
		}
		PackedVector2Array line;
		line.push_back(start);
		Vector2 cur = start;
		auto conic = [&](const Vector2 &p_c, const Vector2 &p_to) {
			const float len = (p_c - cur).length() + (p_to - p_c).length();
			const int steps = CLAMP((int)(len / 1.5f) + 2, 3, 24);
			for (int k = 1; k <= steps; k++) {
				const float t = (float)k / steps;
				line.push_back(cur * ((1 - t) * (1 - t)) + p_c * (2 * (1 - t) * t) + p_to * (t * t));
			}
			cur = p_to;
		};
		auto cubic = [&](const Vector2 &p_c1, const Vector2 &p_c2, const Vector2 &p_to) {
			const float len = (p_c1 - cur).length() + (p_c2 - p_c1).length() + (p_to - p_c2).length();
			const int steps = CLAMP((int)(len / 1.5f) + 2, 3, 32);
			for (int k = 1; k <= steps; k++) {
				const float t = (float)k / steps;
				const float u = 1 - t;
				line.push_back(cur * (u * u * u) + p_c1 * (3 * u * u * t) + p_c2 * (3 * u * t * t) + p_to * (t * t * t));
			}
			cur = p_to;
		};
		int i = first;
		const int stop = first + count;
		while (i < stop) {
			const int t0 = tag(i);
			if (t0 == 1) {
				cur = at(i);
				line.push_back(cur);
				i++;
			} else if (t0 == 0) {
				const Vector2 control = at(i);
				if (i + 1 < stop && tag(i + 1) == 0) {
					conic(control, (control + at(i + 1)) * 0.5f); // two controls in a row: the curve ends halfway between them
					i++;
				} else if (i + 1 < stop) {
					conic(control, at(i + 1));
					i += 2;
				} else {
					conic(control, start); // the last control: the curve closes on the start
					i++;
				}
			} else if (i + 1 < stop) {
				cubic(at(i), at(i + 1), i + 2 < stop ? at(i + 2) : start);
				i += 3;
			} else {
				i++;
			}
		}
		if (!cur.is_equal_approx(start)) {
			line.push_back(start);
		}
		if (line.size() >= 3) {
			r_out.push_back(line);
		}
		begin = end + 1;
	}
}

// The text server strokes a glyph with round joins; Chrome's text stroke has miter joins (limit 4). The sharp corners of the outline
// get the wedge between the round join and the miter tip, in the stroke's colour: p_half is half the stroke's width, and the glyph is
// drawn p_scale times its size under a transform that scales it back (as the ring is).
static void draw_miter_corners(const RID &p_font, const RID &p_canvas, int p_size, const Vector2 &p_origin, int64_t p_index, const Color &p_color, float p_half, float p_scale) {
	Vector<PackedVector2Array> lines;
	glyph_outline_polylines(p_font, p_size, p_index, lines);
	if (lines.is_empty() || p_half <= 0.0f) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	const Vector2 anchor(Math::floor(4.0f * (p_origin.x * p_scale + 0.125f)) / 4.0f, Math::floor(p_origin.y * p_scale));
	const float h = p_half * p_scale;
	Vector<Color> colors;
	colors.push_back(p_color);
	colors.push_back(p_color);
	colors.push_back(p_color);
	colors.push_back(p_color);
	for (const PackedVector2Array &line : lines) {
		const int n = line.size() - 1; // the last point is the first again
		for (int i = 0; i < n; i++) {
			const Vector2 prev = line[(i + n - 1) % n], at = line[i], next = line[i + 1];
			Vector2 d1 = at - prev, d2 = next - at;
			if (d1.length_squared() < 0.0001f || d2.length_squared() < 0.0001f) {
				continue;
			}
			d1 = d1.normalized();
			d2 = d2.normalized();
			// A corner is a turn of more than about 30 degrees: the smaller steps of a flattened curve are smooth.
			if (d1.dot(d2) > 0.87f) {
				continue;
			}
			// The normals on the outer side of the turn (the side the join opens on).
			Vector2 o1(d1.y, -d1.x), o2(d2.y, -d2.x);
			if (o1.dot(d2) > 0.0f) {
				o1 = -o1;
			}
			if (o2.dot(d1) < 0.0f) {
				o2 = -o2;
			}
			const float denom = 1.0f + o1.dot(o2);
			if (denom < 0.0001f) {
				continue;
			}
			const Vector2 tip = (o1 + o2) * (1.0f / denom); // in units of the half width
			if (tip.length() > 4.0f) {
				continue; // past the miter limit: the join stays as the text server drew it
			}
			const Vector2 c = anchor + at * p_scale;
			Vector<Vector2> wedge;
			wedge.push_back(c + o1 * h);
			wedge.push_back(c + tip * h);
			wedge.push_back(c + o2 * h);
			wedge.push_back(c);
			rs->canvas_item_add_polygon(p_canvas, wedge, colors);
		}
	}
}

// TextServer::shaped_text_draw() (servers/text/text_server.cpp, horizontal text, no clipping), except that with p_msdf each glyph
// is drawn from the MSDF twin of its font when there is one. Layout shaped the text with the bitmap fonts, so the glyph indices and
// positions are the ones they have; the twin is the same face with the multichannel signed distance field on.
void CanvasPainter::_draw_glyphs(const RID &p_shaped, const RID &p_canvas, const Vector2 &p_pos, const Color &p_color, bool p_msdf, float p_outline, float p_scale, const GlyphFxDraw *p_fx, bool p_union, int p_glyph_from, int p_glyph_to) {
	if (!p_pos.is_finite() || Math::abs(p_pos.x) > 1e8f || Math::abs(p_pos.y) > 1e8f) {
		return; // A position the text server turns into integers (glyph index bits): nothing to see there anyway.
	}
	if (!p_msdf && p_outline <= 0.0f && !p_fx) {
		static const bool quads = _env_on("GODOT_HTML_UI_GLYPH_QUADS"); // plain glyphs from the table, not from the text server
		static LocalVector<GlyphQuadCache::Quad> placed; // (kept for its storage; resolve() refuses other threads)
		if (quads && Thread::is_main_thread() && GlyphQuadCache::resolve(p_shaped, p_pos, placed)) {
			RenderingServer *server = RenderingServer::get_singleton();
			for (const GlyphQuadCache::Quad &q : placed) {
				server->canvas_item_add_texture_rect_region(p_canvas, q.rect, q.texture, q.uv, p_color, false, false);
			}
		} else {
			TS->shaped_text_draw(p_shaped, p_canvas, p_pos, -1, -1, p_color);
		}
		return;
	}
	if (p_msdf) {
		GlyphCache::note_drawn(); // (the MSDF glyphs this makes are kept for the next run when `html_ui/text/glyph_cache_folder` is set)
	}
	const bool rtl = TS->shaped_text_get_direction(p_shaped) == TextServer::DIRECTION_RTL;
	const int ellipsis_pos = TS->shaped_text_get_ellipsis_pos(p_shaped);
	const int trim_pos = TS->shaped_text_get_trim_pos(p_shaped);
	const Glyph *ellipsis_glyphs = TS->shaped_text_get_ellipsis_glyphs(p_shaped);
	const int ellipsis_count = TS->shaped_text_get_ellipsis_glyph_count(p_shaped);
	const int count = TS->shaped_text_get_glyph_count(p_shaped);
	const Glyph *glyphs = TS->shaped_text_get_glyphs(p_shaped);
	RenderingServer *rs = RenderingServer::get_singleton();
	RID last_from;
	RID last_to;
	Vector2 ofs;
	// p_index: the glyph's place in the shaped text, which p_fx has the state of (-1 for the ellipsis' glyphs).
	auto draw = [&](const Glyph &p_glyph, int p_index) {
		RID font = p_glyph.font_rid;
		if (font != last_from) {
			last_from = font;
			last_to = p_msdf ? FontResolver::msdf_twin_rid(font) : RID(); // (typewriter and effect text pass here too, with bitmap glyphs)
		}
		for (int j = 0; j < p_glyph.repeat; j++) {
			// (a glyph outside the range still moves the pen)
			const bool in_range = p_index < 0 ? p_glyph_to < 0 : (p_index >= p_glyph_from && (p_glyph_to < 0 || p_index < p_glyph_to));
			if (in_range && p_glyph.font_rid.is_valid()) {
				Color color = p_color;
				bool turned = false;
				bool shown = true;
				Vector2 glyph_pos = ofs + p_pos + Vector2(p_glyph.x_off, p_glyph.y_off);
				if (p_fx) {
					GlyphFx fx;
					if (p_index >= 0 && p_index < p_fx->count) {
						fx = p_fx->states[p_index];
					} else {
						fx.visible = p_fx->all_visible;
					}
					shown = fx.visible;
					if (shown) {
						if (p_fx->alpha_only) {
							color.a *= fx.tint.a;
						} else if (fx.replace_rgb) {
							color = Color(fx.tint.r, fx.tint.g, fx.tint.b, p_color.a * fx.tint.a);
						} else {
							color = p_color * fx.tint;
						}
						if (fx.has_transform()) {
							// About the middle of the glyph's cell, in the space the glyph is drawn in (the stroke's is p_scale times the text's).
							const float k = p_outline > 0.0f ? p_scale : 1.0f;
							const Vector2 pivot = (glyph_pos + Vector2(p_glyph.advance * 0.5f, -(float)p_glyph.font_size * 0.35f)) * k;
							const float c = Math::cos(fx.rotation), sn = Math::sin(fx.rotation);
							Transform2D lin;
							lin.columns[0] = Vector2(c * fx.sx, sn * fx.sx);
							lin.columns[1] = Vector2(-sn * fx.sy, c * fx.sy);
							lin.columns[2] = pivot + Vector2(fx.dx, fx.dy) * k - lin.basis_xform(pivot);
							rs->canvas_item_add_set_transform(p_canvas, p_fx->base * lin);
							turned = true;
						}
					}
				}
				if (shown) {
					if (p_outline > 0.0f) {
						// The stroke: the glyphs' outline ring at p_scale times the size (a ring is a whole number of pixels wide), drawn under a
						// transform that scales it back, so a half-pixel radius is a one-pixel ring at twice the size.
						TS->font_draw_glyph_outline(font, p_canvas, (int64_t)Math::round(p_glyph.font_size * p_scale), (int64_t)Math::round(p_outline * p_scale), glyph_pos * p_scale, p_glyph.index, color);
						if (color.a >= 0.999f || p_union) {
							draw_miter_corners(font, p_canvas, p_glyph.font_size, glyph_pos, p_glyph.index, color, p_outline * 0.25f, p_scale);
						}
					} else {
						TS->font_draw_glyph(last_to.is_valid() ? last_to : font, p_canvas, p_glyph.font_size, glyph_pos, p_glyph.index, color);
					}
				}
				if (turned) {
					rs->canvas_item_add_set_transform(p_canvas, p_fx->base);
				}
			}
			ofs.x += p_glyph.advance;
		}
	};
	if (rtl && ellipsis_pos >= 0) {
		for (int i = ellipsis_count - 1; i >= 0; i--) {
			draw(ellipsis_glyphs[i], -1);
		}
	}
	for (int i = 0; i < count; i++) {
		if (trim_pos >= 0) {
			if (rtl) {
				if (i < trim_pos) {
					continue;
				}
			} else if (i >= trim_pos) {
				break;
			}
		}
		draw(glyphs[i], i);
	}
	if (!rtl && ellipsis_pos >= 0) {
		for (int i = 0; i < ellipsis_count; i++) {
			draw(ellipsis_glyphs[i], -1);
		}
	}
}

// The text of a fragment laid out in a vertical frame, drawn in its own flow. Layout shaped the text horizontally, as a line in the
// frame of its flow, and placed it by what it measured; here every glyph is put where the line puts it: along the page's y axis from
// the line's start (its end, bottom to top, for sideways-lr), upright glyphs with the vertical origin the text server gives a glyph
// shaped for vertical text (the middle of the cell across the line, and the font's vertical origin along it).
void CanvasPainter::_draw_vertical_text(const Box &p_box, const TextFragment &p_frag, const ComputedStyle *p_style, const RID &p_canvas, const Vector2 &p_offset, const Color &p_color, bool p_msdf, const GlyphFx *p_fx, bool p_alpha_only) {
	const int count = TS->shaped_text_get_glyph_count(p_frag.shaped);
	const Glyph *glyphs = TS->shaped_text_get_glyphs(p_frag.shaped);
	if (count <= 0 || !glyphs) {
		return;
	}
	if (p_msdf) {
		GlyphCache::note_drawn();
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	if (p_frag.combined) {
		// text-combine-upright: the characters side by side, as on a horizontal line, squeezed to fit and centred in the one-em cell.
		const float natural = (float)TS->shaped_text_get_size(p_frag.shaped).x;
		const Vector2 centre = p_frag.rect.get_center() + p_offset;
		const float baseline = centre.y + ((float)TS->shaped_text_get_ascent(p_frag.shaped) - (float)TS->shaped_text_get_descent(p_frag.shaped)) / 2.0f;
		Transform2D t;
		t.columns[0].x = p_frag.combine_scale();
		t.columns[2] = Vector2(centre.x, baseline);
		rs->canvas_item_add_set_transform(p_canvas, t);
		_draw_glyphs(p_frag.shaped, p_canvas, Vector2(-natural / 2.0f, 0), p_color, p_msdf);
		rs->canvas_item_add_set_transform(p_canvas, Transform2D());
		return;
	}
	const bool slr = p_frag.flow == FRAME_SLR;
	const float y0 = (slr ? p_frag.rect.position.y + p_frag.rect.size.y : p_frag.rect.position.y);
	const Vector2i range = TS->shaped_text_get_range(p_frag.shaped);
	const float letter = p_style ? p_style->letter_spacing : 0.0f;
	const float word = p_style ? p_style->inherited_text().word_spacing : 0.0f;
	// Per glyph: is it upright, and how far does it advance the line.
	struct Cell {
		bool upright;
		float advance;
	};
	LocalVector<Cell> cells;
	cells.resize(count);
	float total = 0.0f;
	for (int i = 0; i < count; i++) {
		const Glyph &g = glyphs[i];
		const int ci = p_frag.text_start + (g.start - range.x);
		const char32_t ch = ci >= 0 && ci < p_box.text.length() ? p_box.text[ci] : (char32_t)' ';
		const bool virtual_glyph = (g.flags & TextServer::GRAPHEME_IS_VIRTUAL) != 0; // the line-break and justification marks the text server adds
		const bool upright = !virtual_glyph && p_frag.central && g.font_rid.is_valid() && char_is_upright(ch, p_frag.orientation);
		float adv = virtual_glyph ? 0.0f : upright ? upright_glyph_advance(TS.ptr(), g)
												   : g.advance;
		if (g.count > 0 && !virtual_glyph) {
			adv += letter;
			if (ch == 0x20 || ch == 0xA0) {
				adv += word;
			}
		}
		cells[i] = { upright, adv * (float)MAX(1, (int)g.repeat) };
		total += cells[i].advance;
	}
	// The glyphs were shaped at a whole-pixel size: stretch the line to the length layout gave it, for the small differences that makes.
	float stretch = 1.0f;
	if (!p_frag.ellipsis && total > 1.0f && p_frag.rect.size.y > 1.0f) {
		const float ratio = p_frag.rect.size.y / total;
		if (Math::abs(ratio - 1.0f) > 0.0005f && Math::abs(ratio - 1.0f) < 0.03f) {
			stretch = ratio;
		}
	}
	// Local coordinates of a sideways glyph: u along the line, v across it towards the line's under side. Sideways text is turned a
	// quarter clockwise (vertical-rl, vertical-lr, sideways-rl) or counter-clockwise (sideways-lr), its alphabetic baseline on the
	// alphabetic baseline of the fragment.
	Transform2D turned;
	if (slr) {
		turned.columns[0] = Vector2(0, -1);
		turned.columns[1] = Vector2(1, 0);
	} else {
		turned.columns[0] = Vector2(0, 1);
		turned.columns[1] = Vector2(-1, 0);
	}
	turned.columns[2] = Vector2(p_frag.alpha_baseline(), y0) + p_offset;
	bool is_turned = false;
	float u = p_frag.inset();
	RID last_from, last_to;
	bool has_fx_t = false;
	HashMap<uint64_t, float> face_shifts; // (font, size) -> how far its upright glyphs stand off the line's central baseline
	for (int i = 0; i < count; i++) {
		const Glyph &g = glyphs[i];
		const Cell &cell = cells[i];
		// A typewriter and the colour of a text effect reach vertical text; so do the offsets of the glyphs that stand upright.
		const GlyphFx *gfx = p_fx ? &p_fx[i] : nullptr;
		Color glyph_color = p_color;
		if (gfx) {
			if (p_alpha_only) {
				glyph_color.a *= gfx->tint.a; // a text-shadow of its own colour takes the opacity of the effects, not their colour
			} else if (gfx->replace_rgb) {
				glyph_color = Color(gfx->tint.r, gfx->tint.g, gfx->tint.b, p_color.a * gfx->tint.a);
			} else {
				glyph_color = p_color * gfx->tint;
			}
		}
		if (gfx && !gfx->visible) {
			// not shown yet: it keeps its place in the line
		} else if (g.font_rid.is_valid() && !(g.flags & TextServer::GRAPHEME_IS_VIRTUAL)) {
			// What the effects do to the glyph's place, turn and size: about the middle of its cell, in the page's axes (so a glyph that
			// stands upright and one that lies on its side turn the same way, and a lift is a lift).
			Transform2D fx_t;
			if (gfx && gfx->has_transform() && (cell.upright ? gfx->has_linear_transform() : true)) {
				const Vector2 pivot = cell.upright ? Vector2(p_frag.baseline, y0 + (u + cell.advance * 0.5f) * stretch) + p_offset : turned.xform(Vector2((u + cell.advance * 0.5f) * stretch, -(float)g.font_size * 0.35f));
				const float c = Math::cos(gfx->rotation), sn = Math::sin(gfx->rotation);
				fx_t.columns[0] = Vector2(c * gfx->sx, sn * gfx->sx);
				fx_t.columns[1] = Vector2(-sn * gfx->sy, c * gfx->sy);
				fx_t.columns[2] = pivot + Vector2(gfx->dx, gfx->dy) - fx_t.basis_xform(pivot);
				has_fx_t = true;
			} else {
				has_fx_t = false;
			}
			if (g.font_rid != last_from) {
				last_from = g.font_rid;
				last_to = p_msdf ? FontResolver::msdf_twin_rid(g.font_rid) : RID();
			}
			const RID font = last_to.is_valid() ? last_to : g.font_rid;
			for (int j = 0; j < MAX(1, (int)g.repeat); j++) {
				if (cell.upright) {
					if (is_turned) {
						rs->canvas_item_add_set_transform(p_canvas, Transform2D());
						is_turned = false;
					}
					const uint64_t key = (g.font_rid.get_id() * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)(uint32_t)g.index << 12) ^ (uint64_t)g.font_size;
					Vector2 origin;
					if (const Vector2 *found = upright_origins.getptr(key)) {
						origin = *found;
					} else {
						// What the text server's own vertical shaping gives this glyph: shape the character alone, upright.
						const int ci = p_frag.text_start + (g.start - range.x);
						RID one = TS->create_shaped_text(TextServer::DIRECTION_LTR, TextServer::ORIENTATION_VERTICAL);
						TypedArray<RID> chain;
						chain.push_back(g.font_rid);
						TS->shaped_text_add_string(one, String::chr(ci >= 0 && ci < p_box.text.length() ? p_box.text[ci] : (char32_t)' '), chain, g.font_size);
						const Glyph *vg = TS->shaped_text_get_glyphs(one);
						origin = TS->shaped_text_get_glyph_count(one) > 0 && vg ? Vector2(vg[0].x_off, vg[0].y_off) : Vector2(-g.advance / 2.0f, g.font_size * 0.88f);
						TS->free_rid(one);
						if (upright_origins.size() >= UPRIGHT_ORIGINS_MAX) {
							upright_origins.clear(); // (a page that sets many fonts and sizes in turn: what it holds is not worth keeping)
						}
						upright_origins[key] = origin;
					}
					// A glyph from another face than the line's own (a fallback for the CJK in Latin text) stands on the central baseline of its
					// face's ascent and descent, which is not the line's: Chrome sets it that much to the right of the line's (the difference of
					// the two halves of ascent minus descent, from the rounded metrics of each).
					float face_shift = 0.0f;
					if (p_frag.central && p_frag.alpha_baseline() != p_frag.baseline) {
						const uint64_t face_key = (g.font_rid.get_id() << 8) ^ (uint64_t)g.font_size;
						if (const float *known = face_shifts.getptr(face_key)) {
							face_shift = *known;
						} else {
							const float size_k = (float)g.font_size / 1000.0f;
							const float face_asc = Math::round((float)TS->font_get_ascent(g.font_rid, 1000) * size_k);
							const float face_desc = Math::round((float)TS->font_get_descent(g.font_rid, 1000) * size_k);
							face_shift = (face_asc - face_desc) * 0.5f - Math::abs(p_frag.alpha_baseline() - p_frag.baseline);
							face_shifts[face_key] = face_shift;
						}
					}
					// (a translation alone moves the glyph; a turn or a scale goes through a transform of its own)
					const Vector2 pos = Vector2(p_frag.baseline + face_shift, y0 + u * stretch) + origin + p_offset + (gfx && !has_fx_t ? Vector2(gfx->dx, gfx->dy) : Vector2());
					if (has_fx_t) {
						rs->canvas_item_add_set_transform(p_canvas, fx_t);
					}
					TS->font_draw_glyph(font, p_canvas, g.font_size, pos, g.index, glyph_color);
					if (has_fx_t) {
						rs->canvas_item_add_set_transform(p_canvas, Transform2D());
					}
				} else {
					if (!is_turned) {
						rs->canvas_item_add_set_transform(p_canvas, turned);
						is_turned = true;
					}
					if (has_fx_t) {
						rs->canvas_item_add_set_transform(p_canvas, fx_t * turned);
					}
					TS->font_draw_glyph(font, p_canvas, g.font_size, Vector2(u * stretch + g.x_off, g.y_off), g.index, glyph_color);
					if (has_fx_t) {
						rs->canvas_item_add_set_transform(p_canvas, turned);
					}
				}
				if (g.repeat > 1) {
					u += cell.advance / (float)g.repeat;
				}
			}
		}
		if (g.repeat <= 1) {
			u += cell.advance;
		}
	}
	if (is_turned) {
		rs->canvas_item_add_set_transform(p_canvas, Transform2D());
	}
	if (p_style && (p_style->text_decoration_line != 0 || p_style->decorations_above.is_valid()) && p_frag.rect.size.y > 0.0f) {
		// The decoration lines run down the line, on the sides the line calls under and over: the left for underline in vertical-rl and
		// vertical-lr (the right in sideways-lr), the right for overline. For text on the central baseline the underline sits at the edge of
		// the content area, where Chrome has it; for text on the alphabetic baseline, at the font's underline offset from the baseline.
		LocalVector<TextDecoration> decorations;
		_text_decorations(p_box, p_style, decorations);
		for (const TextDecoration &deco : decorations) {
			const DecorationMetrics metrics(p_frag.shaped, deco.font_size);
			float thickness = MAX(MAX(1.0f, metrics.underline_thickness), Math::floor(0.1f * deco.font_size)); // (Chrome's lines are a tenth of the font size)
			if (deco.thickness.kind == Length::FIXED && deco.thickness.px > 0.0f) {
				thickness = deco.thickness.px;
			}
			const float under_sign = slr ? 1.0f : -1.0f; // towards the under side
			const float ascent = metrics.ascent;
			const float underline_position = MAX(metrics.underline_position, 0.14f * deco.font_size);
			const float y = p_frag.rect.position.y + p_offset.y, h = p_frag.rect.size.y;
			const Color color = p_offset == Vector2() ? deco.color : p_color; // a text-shadow's decorations are in its colour
			if (deco.line & TEXT_DECORATION_UNDERLINE) {
				// The side: the left of vertical text (the right in sideways-lr), unless text-underline-position says left or right.
				bool on_right = slr;
				if (p_frag.central) { // (Chrome keeps the line of sideways text on its under side whatever left and right say)
					if (deco.underline_position & TEXT_UNDERLINE_RIGHT) {
						on_right = true;
					} else if (deco.underline_position & TEXT_UNDERLINE_LEFT) {
						on_right = false;
					}
				}
				const float offset = deco.underline_offset.kind == Length::FIXED ? deco.underline_offset.resolve(deco.font_size) : 0.0f;
				float x = 0.0f;
				if (p_frag.central) {
					// A thin line keeps inside the content area's edge; a thicker one is centred on it (Chrome).
					if (thickness < 1.5f) {
						x = on_right ? p_frag.rect.get_end().x - 0.5f - thickness : p_frag.rect.position.x + 0.5f;
					} else {
						x = (on_right ? p_frag.rect.get_end().x : p_frag.rect.position.x) - thickness * 0.5f;
					}
					x += on_right ? offset : -offset;
				} else {
					const float sign = on_right ? 1.0f : -1.0f;
					x = p_frag.alpha_baseline() + sign * underline_position - thickness * 0.5f;
					if (deco.underline_offset.kind == Length::FIXED) {
						x = p_frag.alpha_baseline() + (on_right ? offset : -offset - thickness);
					}
				}
				rs->canvas_item_add_rect(p_canvas, Rect2(x + p_offset.x, y, thickness, h), color);
			}
			if (deco.line & TEXT_DECORATION_OVERLINE) {
				float x = 0.0f;
				if (p_frag.central) {
					x = slr ? p_frag.rect.position.x - 1.5f - thickness : p_frag.rect.get_end().x + 1.5f - thickness;
				} else {
					x = p_frag.alpha_baseline() - under_sign * ascent - (slr ? 0.0f : thickness);
				}
				rs->canvas_item_add_rect(p_canvas, Rect2(x + p_offset.x, y, thickness, h), color);
			}
			if (deco.line & TEXT_DECORATION_LINE_THROUGH) {
				const float x = (p_frag.central ? p_frag.baseline : p_frag.alpha_baseline() - under_sign * ascent * 0.32f) - thickness * 0.5f;
				rs->canvas_item_add_rect(p_canvas, Rect2(x + p_offset.x, y, thickness, h), color);
			}
		}
	}
}

void CanvasPainter::_draw_emphasis(const Box &p_box, const TextFragment &p_frag, const ComputedStyle *p_style, const RID &p_canvas, const Color &p_color, const GlyphFx *p_fx) {
	if (!p_style || p_style->inherited_text().text_emphasis_shape == 0 || !p_frag.shaped.is_valid() || p_frag.combined) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	const bool vertical = p_frag.flow != FRAME_H;
	const bool slr = p_frag.flow == FRAME_SLR;
	const float em = p_style->font_size;
	const Color color = p_style->text_emphasis_color_auto ? p_color : p_style->text_emphasis_color;
	const int count = TS->shaped_text_get_glyph_count(p_frag.shaped);
	const Glyph *glyphs = TS->shaped_text_get_glyphs(p_frag.shaped);
	const Vector2i range = TS->shaped_text_get_range(p_frag.shaped);
	if (count <= 0 || !glyphs) {
		return;
	}
	// The side the marks go: over a horizontal line, to the right of a vertical one (left with `left`, or in sideways-lr, where over is the left).
	// the marks sit against the content area, their middle a little into the room beside it (Chrome's measured)
	const float reach = 0.1f * em * (p_style->inherited_text().text_emphasis_shape == 1 ? 1.0f : 1.9f);
	float across = 0.0f;
	if (vertical) {
		across = p_style->text_emphasis_left ? p_frag.rect.position.x - reach : p_frag.rect.get_end().x + reach;
	} else {
		across = p_style->text_emphasis_under ? p_frag.rect.get_end().y + reach : p_frag.rect.position.y - reach;
	}
	float along = vertical ? (slr ? p_frag.rect.get_end().y : p_frag.rect.position.y) : p_frag.rect.position.x;
	along += p_frag.inset() * (slr ? -1.0f : 1.0f);
	const float dir = slr ? -1.0f : 1.0f;
	auto ring = [&](const Vector2 &p_c, float p_r, int p_n, float p_w) {
		Vector<Vector2> pts;
		for (int k = 0; k < p_n; k++) {
			const float a = Math::TAU * (float)k / (float)p_n;
			pts.push_back(p_c + Vector2(Math::cos(a), Math::sin(a)) * p_r);
		}
		pts.push_back(pts[0]);
		rs->canvas_item_add_polyline(p_canvas, pts, Vector<Color>({ color }), p_w, true);
	};
	// A mark drawn as a glyph, as Blink does: the character in the text's font (and its fallbacks) at half the size, its box centred on the
	// character, clear of the content area. With p_must_have, false when no font has the glyph (the mark is then drawn as a shape).
	auto draw_mark_string = [&](const String &p_text, float p_mid, bool p_must_have) -> bool {
		Ref<Font> mark_font = FontResolver::resolve(*p_style);
		if (mark_font.is_null() || mark_font->get_rids().is_empty() || p_text.is_empty()) {
			return false;
		}
		RID mark = TS->create_shaped_text();
		TS->shaped_text_add_string(mark, p_text.substr(0, 1), mark_font->get_rids(), MAX(1, (int)Math::round(em * 0.5f)), Dictionary(), String());
		TS->shaped_text_shape(mark);
		if (p_must_have) {
			const Glyph *mg = TS->shaped_text_get_glyphs(mark);
			if (TS->shaped_text_get_glyph_count(mark) < 1 || !mg || !mg[0].font_rid.is_valid() || mg[0].index == 0) {
				TS->free_rid(mark);
				return false;
			}
		}
		const float mark_adv = (float)TS->shaped_text_get_size(mark).x;
		const float mark_asc = (float)TS->shaped_text_get_ascent(mark), mark_desc = (float)TS->shaped_text_get_descent(mark);
		Vector2 origin;
		if (vertical) {
			// beside the content area on the side the marks go, the mark's box centred on the character
			const float side = p_style->text_emphasis_left ? -1.0f : 1.0f;
			const float edge = p_style->text_emphasis_left ? p_frag.rect.position.x : p_frag.rect.get_end().x;
			origin = Vector2(edge + side * (mark_asc + mark_desc) * 0.5f - mark_adv * 0.5f, p_mid + (mark_asc - mark_desc) * 0.5f);
		} else {
			// Blink: the mark's descent (its ascent under) clears the text's content area
			origin = Vector2(p_mid - mark_adv * 0.5f, p_style->text_emphasis_under ? p_frag.rect.get_end().y + mark_asc : p_frag.rect.position.y - mark_desc);
		}
		TS->shaped_text_draw(mark, p_canvas, origin, -1, -1, color);
		TS->free_rid(mark);
		return true;
	};
	for (int i = 0; i < count; i++) {
		const Glyph &g = glyphs[i];
		if (g.flags & TextServer::GRAPHEME_IS_VIRTUAL) {
			continue;
		}
		const int ci = p_frag.text_start + (g.start - range.x);
		const char32_t ch = ci >= 0 && ci < p_box.text.length() ? p_box.text[ci] : (char32_t)' ';
		float adv = g.advance * (float)MAX(1, (int)g.repeat);
		if (vertical && p_frag.central && g.font_rid.is_valid() && char_is_upright(ch, p_frag.orientation)) {
			adv = upright_glyph_advance(TS.ptr(), g) * (float)MAX(1, (int)g.repeat);
		}
		adv += p_style->letter_spacing;
		const bool blank = ch <= 0x20 || ch == 0xA0 || ch == 0x3000 || ch == 0x200B;
		if (!blank && g.count > 0 && (!p_fx || p_fx[i].visible)) {
			const float mid = along + dir * adv * 0.5f;
			const Vector2 c = vertical ? Vector2(across, mid) : Vector2(mid, across);
			const float filled = p_style->inherited_text().text_emphasis_filled ? 1.0f : 0.0f;
			switch (p_style->inherited_text().text_emphasis_shape) {
				case 1: { // dot: the sizes are the glyphs' (U+2022 and U+25E6 at half the font size), measured against Chrome
					const float r = em * 0.079f;
					if (filled > 0.0f) {
						rs->canvas_item_add_circle(p_canvas, c, r, color);
					} else {
						ring(c, em * 0.07f, 16, MAX(0.6f, em * 0.03f));
					}
				} break;
				case 2: { // circle (U+25CF and U+25CB)
					const float r = em * 0.18f;
					if (filled > 0.0f) {
						rs->canvas_item_add_circle(p_canvas, c, r, color);
					} else {
						const float stroke = MAX(0.7f, em * 0.04f);
						ring(c, r - stroke * 0.5f, 24, stroke);
					}
				} break;
				case 3: { // double circle: a ring with a dot in it (U+25C9 and U+25CE), the sizes measured from Noto Sans CJK's glyphs
					const float stroke = MAX(0.5f, em * 0.03f);
					ring(c, em * 0.175f, 24, stroke);
					if (filled > 0.0f) {
						rs->canvas_item_add_circle(p_canvas, c, em * 0.12f, color);
					} else {
						ring(c, em * 0.07f, 16, stroke);
					}
				} break;
				case 6: { // a string: its first character, in the text's font at half the size (Blink's emphasis mark font)
					draw_mark_string(p_style->inherited_text().text_emphasis_string, mid, false);
				} break;
				case 4: { // triangle: the glyph is ▲, pointing up whichever way the text runs
					const float w = em * 0.211f, h = em * 0.359f;
					Vector<Vector2> pts;
					pts.push_back(c + Vector2(0, -h * 0.5f));
					pts.push_back(c + Vector2(-w, h * 0.5f));
					pts.push_back(c + Vector2(w, h * 0.5f));
					if (filled > 0.0f) {
						Vector<Color> cols;
						cols.push_back(color);
						rs->canvas_item_add_polygon(p_canvas, pts, cols);
					} else {
						pts.push_back(pts[0]);
						rs->canvas_item_add_polyline(p_canvas, pts, Vector<Color>({ color }), MAX(0.7f, em * 0.035f), true);
					}
				} break;
				default: { // sesame (U+FE45 and U+FE46): the silhouette of Noto Sans CJK's tadpole, in ems of the text's font, about the mark's middle
					static const float SESAME_FILLED[][2] = { { -0.163f, -0.150f }, { -0.141f, -0.160f }, { -0.119f, -0.155f }, { -0.098f, -0.150f }, { -0.076f, -0.140f }, { -0.054f, -0.130f }, { -0.033f, -0.125f }, { -0.011f, -0.115f }, { 0.011f, -0.100f }, { 0.033f, -0.090f }, { 0.054f, -0.075f }, { 0.076f, -0.060f }, { 0.098f, -0.040f }, { 0.119f, -0.020f }, { 0.141f, 0.020f }, { 0.163f, 0.095f }, { 0.163f, 0.105f }, { 0.141f, 0.150f }, { 0.119f, 0.165f }, { 0.098f, 0.165f }, { 0.076f, 0.160f }, { 0.054f, 0.135f }, { 0.033f, 0.095f }, { 0.011f, 0.055f }, { -0.011f, 0.015f }, { -0.033f, -0.010f }, { -0.054f, -0.040f }, { -0.076f, -0.065f }, { -0.098f, -0.085f }, { -0.119f, -0.105f }, { -0.141f, -0.125f }, { -0.163f, -0.145f } };
					static const float SESAME_OPEN[][2] = { { -0.155f, -0.145f }, { -0.134f, -0.165f }, { -0.114f, -0.155f }, { -0.093f, -0.150f }, { -0.072f, -0.140f }, { -0.052f, -0.135f }, { -0.031f, -0.125f }, { -0.010f, -0.115f }, { 0.010f, -0.105f }, { 0.031f, -0.095f }, { 0.052f, -0.080f }, { 0.072f, -0.065f }, { 0.093f, -0.045f }, { 0.114f, -0.020f }, { 0.134f, 0.005f }, { 0.155f, 0.060f }, { 0.155f, 0.120f }, { 0.134f, 0.150f }, { 0.114f, 0.160f }, { 0.093f, 0.165f }, { 0.072f, 0.160f }, { 0.052f, 0.140f }, { 0.031f, 0.110f }, { 0.010f, 0.075f }, { -0.010f, 0.040f }, { -0.031f, 0.010f }, { -0.052f, -0.020f }, { -0.072f, -0.050f }, { -0.093f, -0.080f }, { -0.114f, -0.100f }, { -0.134f, -0.120f }, { -0.155f, -0.135f } };
					const float (*shape)[2] = filled > 0.0f ? SESAME_FILLED : SESAME_OPEN;
					Vector<Vector2> pts;
					for (int k = 0; k < 32; k++) {
						pts.push_back(c + Vector2(shape[k][0], shape[k][1]) * em);
					}
					if (filled > 0.0f) {
						Vector<Color> cols;
						cols.push_back(color);
						rs->canvas_item_add_polygon(p_canvas, pts, cols);
					} else {
						pts.push_back(pts[0]);
						rs->canvas_item_add_polyline(p_canvas, pts, Vector<Color>({ color }), MAX(0.5f, em * 0.025f), true);
					}
				} break;
			}
		}
		along += dir * adv;
	}
}

// Before a text's MSDF glyphs are drawn: when one of them has not been asked for yet, the glyphs of every MSDF text about to be drawn are
// made together, on the worker threads, instead of one at a time as each is first drawn (most of a page's first open, task 1222). A
// glyph this misses is made when it is drawn, as ever, so it only has to be right about most of them.
void CanvasPainter::_make_msdf_glyphs(const TextFragment &p_frag, const ComputedStyle *p_style) {
	if (rows_only || !Thread::is_main_thread()) {
		return; // (nothing is drawn, or the set is not ours to touch)
	}
	if (!msdf_glyphs_asked) {
		msdf_glyphs_asked = memnew((HashSet<GlyphPlaceKey, GlyphPlaceKey>));
	}
	HashSet<GlyphPlaceKey, GlyphPlaceKey> &asked = *msdf_glyphs_asked;
	static uint64_t fonts_seen = 0;
	if (asked.size() > 65536 || fonts_seen != FontResolver::get_release_serial()) {
		asked.clear();
		fonts_seen = FontResolver::get_release_serial();
	}
	const Glyph *own = TS->shaped_text_get_glyphs(p_frag.shaped);
	const int64_t own_count = TS->shaped_text_get_glyph_count(p_frag.shaped);
	bool missing = false;
	for (int64_t i = 0; i < own_count && !missing; i++) {
		missing = own[i].font_rid.is_valid() && !asked.has(GlyphPlaceKey{ own[i].font_rid.get_id(), (uint64_t)(uint32_t)own[i].index });
	}
	static const StringName make = "msdf_make_glyphs";
	if (!missing || !TS->has_method(make)) { // (another text server: each glyph is made when it is drawn)
		return;
	}
	HashMap<RID, PackedInt32Array> wanted; // by MSDF font, in the order they are drawn
	auto want = [&](const TextFragment &p_text, const ComputedStyle *p_text_style) {
		if (!msdf_resolved.has(p_text_style)) {
			msdf_resolved.insert(p_text_style);
			FontResolver::resolve_msdf(*p_text_style); // Registers the twins looked up below.
		}
		const Glyph *glyphs = TS->shaped_text_get_glyphs(p_text.shaped);
		const int64_t count = TS->shaped_text_get_glyph_count(p_text.shaped);
		for (int64_t i = 0; i < count; i++) {
			const GlyphPlaceKey key{ glyphs[i].font_rid.get_id(), (uint64_t)(uint32_t)glyphs[i].index };
			if (!glyphs[i].font_rid.is_valid() || asked.has(key)) {
				continue;
			}
			asked.insert(key);
			const RID twin = FontResolver::msdf_twin_rid(glyphs[i].font_rid);
			if (twin.is_valid()) {
				wanted[twin].push_back(glyphs[i].index);
			}
		}
	};
	want(p_frag, p_style);
	const int count = _op_count();
	for (int i = 0; i < count; i++) {
		const PaintOp &op = _op_at(i);
		if (op.type != PAINT_TEXT || !op.text_msdf || op.box >= (BoxId)tree->boxes.size()) {
			continue;
		}
		const Box &box = tree->boxes[op.box];
		if (op.text_fragment < 0 || op.text_fragment >= (int)box.text_fragments.size()) {
			continue;
		}
		const TextFragment &frag = box.text_fragments[op.text_fragment];
		const ComputedStyle *style = frag.style() ? frag.style() : box.style;
		if (frag.shaped.is_valid() && style) {
			want(frag, style);
		}
	}
	Dictionary glyphs;
	for (const KeyValue<RID, PackedInt32Array> &font : wanted) {
		glyphs[font.key] = font.value;
	}
	stats.msdf_batched += (int)(int64_t)TS->call(make, glyphs);
	stats.msdf_batches++;
}

void CanvasPainter::_draw_text(const PaintOp &p_op) {
	stats.texts++;
	ERR_FAIL_UNSIGNED_INDEX(p_op.box, tree->boxes.size());
	const Box &box = tree->boxes[p_op.box];
	ERR_FAIL_INDEX(p_op.text_fragment, box.text_fragments.size());
	const TextFragment &frag = box.text_fragments[p_op.text_fragment];
	if (!frag.shaped.is_valid()) {
		return;
	}
	const ComputedStyle *style = frag.style() ? frag.style() : box.style; // the first line of a block with ::first-line has its own
	RID run = _run();
	// A typewriter or text effects: the state of each glyph of the fragment (paint/text_fx_frame.h).
	const GlyphFx *fx_states = nullptr;
	int fx_count = 0;
	bool fx_all_visible = true;
	if (p_op.x().fx_begin >= 0 && list && p_op.x().fx_count > 0 && p_op.x().fx_begin + p_op.x().fx_count <= _glyph_fx().size()) {
		fx_states = _glyph_fx().ptr() + p_op.x().fx_begin;
		fx_count = p_op.x().fx_count;
		for (int i = 0; i < fx_count; i++) {
			fx_all_visible = fx_all_visible && fx_states[i].visible;
		}
	}
	if (p_op.text_msdf && style) {
		_make_msdf_glyphs(frag, style);
	}
	if (frag.flow != FRAME_H) {
		if (p_op.text_msdf && style && !msdf_resolved.has(style)) {
			// The horizontal path below registers the MSDF fonts the glyphs look up; vertical text needs them too (a twin that was
			// not made drew bitmap glyphs, or MSDF ones when another text had made it: task 677).
			msdf_resolved.insert(style);
			FontResolver::resolve_msdf(*style);
		}
		if (style) {
			for (int i = style->inherited_text().text_shadow.size() - 1; i >= 0; i--) {
				const Shadow &sh = style->inherited_text().text_shadow[i];
				_draw_vertical_text(box, frag, style, run, Vector2(sh.offset_x, sh.offset_y), sh.color, p_op.text_msdf && style, fx_states, !sh.current_color);
			}
		}
		_draw_vertical_text(box, frag, style, run, Vector2(), p_op.color, p_op.text_msdf && style, fx_states);
		_draw_emphasis(box, frag, style, run, p_op.color, fx_states);
		return;
	}
	// A drop-shadow of a filtered text box (PaintOp::text_part 3, task 560) is the glyphs again, moved.
	const Vector2 origin = Vector2(frag.rect.position.x + frag.inset(), frag.baseline) + (p_op.text_part == 3 ? p_op.x().text_shift : Vector2());
	if (record_digest) { // the glyphs the text server will draw, not the key that stood for them
		cur_digest = hbytes(hbytes(cur_digest, &origin, sizeof(Vector2)), &p_op.color, sizeof(Color));
		cur_digest = hbytes(cur_digest, &frag.rect, sizeof(Rect2));
		cur_digest = hmix(cur_digest, p_op.text_msdf ? 1 : 0);
		cur_digest = hfloat(cur_digest, p_op.x().stroke_width);
		cur_digest = hbytes(cur_digest, &p_op.x().stroke_color, sizeof(Color));
		cur_digest = hmix(cur_digest, (p_op.stroke_first ? 1 : 0) | (p_op.text_part << 1));
		cur_digest = hmix(cur_digest, ((uint64_t)(uint32_t)p_op.x().glyph_from << 32) | (uint32_t)p_op.x().glyph_to);
		const Glyph *glyphs = TS->shaped_text_get_glyphs(frag.shaped);
		const int64_t glyph_count = TS->shaped_text_get_glyph_count(frag.shaped);
		for (int64_t g = 0; g < glyph_count; g++) {
			cur_digest = hmix(cur_digest, (uint64_t)glyphs[g].index | ((uint64_t)glyphs[g].count << 32) | ((uint64_t)glyphs[g].repeat << 48));
			cur_digest = hmix(cur_digest, glyphs[g].font_rid.get_id());
			cur_digest = hfloat(hfloat(hfloat(cur_digest, glyphs[g].advance), glyphs[g].x_off), glyphs[g].y_off);
			cur_digest = hmix(cur_digest, (uint64_t)glyphs[g].font_size);
		}
		if (style) {
			for (const Shadow &sh : style->inherited_text().text_shadow) {
				cur_digest = hshadow(cur_digest, sh);
			}
			cur_digest = _hash_decorations(cur_digest, box, style);
		}
	}
	// Layout measures letter- and word-spacing itself (inline_layout.cpp keeps the TextServer's spacing at 0), so the glyphs
	// are given the same spacing here, rounded to whole pixels as the TextServer takes it; the stretch below absorbs the rest.
	if (style && (style->letter_spacing != 0.0f || style->inherited_text().word_spacing != 0.0f)) {
		TS->shaped_text_set_spacing(frag.shaped, TextServer::SPACING_GLYPH, (int64_t)Math::round(style->letter_spacing));
		TS->shaped_text_set_spacing(frag.shaped, TextServer::SPACING_SPACE, (int64_t)Math::round(style->inherited_text().word_spacing));
	}
	// Layout places text at fractional font sizes by scaling the advances, but the glyphs were shaped at the rounded integer
	// size: stretch the run horizontally about its origin so it fills the laid-out width exactly (only for the small
	// differences that rounding causes; letter-spacing, justification or ellipsis make the widths differ on purpose).
	RenderingServer *rs_text = RenderingServer::get_singleton();
	// MSDF glyphs scale to any size, so the fractional part of font-size can show: the text server shaped at the rounded size, and the
	// bitmap path only stretches horizontally to the laid-out width. Here the glyphs also stretch vertically, by the same factor.
	const bool msdf = p_op.text_msdf && style;
	float size_ratio = 1.0f;
	if (msdf) {
		const Glyph *g0 = TS->shaped_text_get_glyphs(frag.shaped);
		if (TS->shaped_text_get_glyph_count(frag.shaped) > 0 && g0[0].font_size > 0) {
			size_ratio = CLAMP(style->font_size / (float)g0[0].font_size, 0.75f, 1.34f);
		}
		if (!msdf_resolved.has(style)) { // once a replay for each style, not once for each fragment drawn
			msdf_resolved.insert(style);
			FontResolver::resolve_msdf(*style); // Registers the MSDF fonts the glyphs below look up.
		}
	}
	bool scaled = false;
	Transform2D base_transform; // what the run is drawn under: the stretch below, or nothing
	if (!frag.ellipsis) {
		const float shaped_w = (float)TS->shaped_text_get_size(frag.shaped).x;
		if (shaped_w > 1.0f && frag.rect.size.x > 1.0f) {
			const float ratio = frag.rect.size.x / shaped_w;
			if (Math::abs(ratio - 1.0f) > 0.0005f && Math::abs(ratio - 1.0f) < 0.03f) {
				Transform2D t;
				t.columns[0].x = ratio;
				t.columns[2].x = origin.x * (1.0f - ratio);
				if (msdf) {
					t.columns[1].y = size_ratio;
					t.columns[2].y = origin.y * (1.0f - size_ratio);
				}
				rs_text->canvas_item_add_set_transform(run, t);
				base_transform = t;
				scaled = true;
			}
		}
	}
	if (msdf && !scaled && Math::abs(size_ratio - 1.0f) > 0.0005f) {
		Transform2D t;
		t.columns[1].y = size_ratio;
		t.columns[2].y = origin.y * (1.0f - size_ratio);
		rs_text->canvas_item_add_set_transform(run, t);
		base_transform = t;
		scaled = true;
	}
	// A translucent stroke is drawn on its own, in a group (PaintOp::text_part).
	const bool do_stroke = p_op.text_part != 2;
	const bool do_rest = p_op.text_part != 1;
	if (style && do_rest && p_op.text_part != 3) {
		// Blur is not drawn: a text-shadow is the glyphs again, offset, in the shadow's colour (first shadow on top).
		GlyphFxDraw shadow_fx;
		if (fx_states) {
			shadow_fx.states = fx_states;
			shadow_fx.count = fx_count;
			shadow_fx.base = base_transform;
			shadow_fx.all_visible = fx_all_visible;
		}
		for (int i = style->inherited_text().text_shadow.size() - 1; i >= 0; i--) {
			const Shadow &sh = style->inherited_text().text_shadow[i];
			shadow_fx.alpha_only = !sh.current_color; // a shadow in the text's own colour takes an effect's colour; one of its own colour only its opacity
			_draw_glyphs(frag.shaped, run, origin + Vector2(sh.offset_x, sh.offset_y), sh.color, msdf, 0.0f, 1.0f, fx_states ? &shadow_fx : nullptr);
		}
	}
	// -webkit-text-stroke: Chrome centres the stroke on the outline, which is a ring of the glyph's outline as wide as the stroke. The
	// text server's outline of size N is such a ring N/2 px wide, in whole pixels: so N is twice the stroke width, and a width that is
	// not a half pixel multiple is made at 2, 3 or 4 times the size, whichever gets nearest, and scaled back. paint-order says
	// whether the fill covers the inner half of the ring.
	auto draw_stroke_of = [&](const RID &p_shaped, const Vector2 &p_origin, bool p_use_fx) {
		if (p_op.x().stroke_width <= 0.0f || !do_stroke) {
			return;
		}
		const float n = p_op.x().stroke_width * 2.0f;
		float best_error = 1e9f;
		float scale = 1.0f;
		for (int k = 1; k <= 4; k++) {
			const float e = Math::abs(n * k - Math::round(n * k)) / k;
			if (e < best_error - 0.001f) {
				best_error = e;
				scale = (float)k;
			}
		}
		if (Math::round(n * scale) < 1.0f) {
			return;
		}
		const Transform2D stroke_base = base_transform * Transform2D().scaled(Vector2(1.0f / scale, 1.0f / scale));
		rs_text->canvas_item_add_set_transform(run, stroke_base);
		GlyphFxDraw stroke_fx;
		if (fx_states && p_use_fx) {
			stroke_fx.states = fx_states;
			stroke_fx.count = fx_count;
			stroke_fx.base = stroke_base;
			stroke_fx.alpha_only = true;
			stroke_fx.all_visible = fx_all_visible;
		}
		_draw_glyphs(p_shaped, run, p_origin, p_op.x().stroke_color, false, n, scale, fx_states && p_use_fx ? &stroke_fx : nullptr, p_op.text_part == 1, p_use_fx ? p_op.x().glyph_from : 0, p_use_fx ? p_op.x().glyph_to : -1); // (the ellipsis is a text of its own: the range is of the line's glyphs)
		rs_text->canvas_item_add_set_transform(run, base_transform);
	};
	auto draw_stroke = [&]() { draw_stroke_of(frag.shaped, origin, true); };
	if (p_op.stroke_first) {
		draw_stroke();
	}
	GlyphFxDraw fill_fx;
	if (fx_states) {
		fill_fx.states = fx_states;
		fill_fx.count = fx_count;
		fill_fx.base = base_transform;
		fill_fx.all_visible = fx_all_visible;
	}
	if (do_rest) {
		_draw_glyphs(frag.shaped, run, origin, p_op.color, msdf, 0.0f, 1.0f, fx_states ? &fill_fx : nullptr);
	}
	if (!p_op.stroke_first) {
		draw_stroke();
	}
	if (frag.ellipsis && style && fx_all_visible) {
		// text-overflow: ellipsis and the last line of a -webkit-line-clamp: layout cut the text and left room for the ellipsis after it.
		Ref<Font> font = FontResolver::resolve(*style);
		if (font.is_valid()) {
			RID ellipsis = TS->create_shaped_text();
			TS->shaped_text_add_string(ellipsis, String::chr(0x2026), font->get_rids(), MAX(1, (int)Math::round(style->font_size)), Dictionary(), String());
			const float ellipsis_x = frag.ellipsis_leading ? -(float)TS->shaped_text_get_width(ellipsis) : frag.rect.size.x;
			// The ellipsis is text like the rest: -webkit-text-stroke strokes it, on the same side of the fill.
			const Vector2 ellipsis_origin = origin + Vector2(ellipsis_x, 0);
			if (p_op.stroke_first && p_op.x().glyph_to < 0) {
				draw_stroke_of(ellipsis, ellipsis_origin, false);
			}
			if (do_rest) {
				_draw_glyphs(ellipsis, run, ellipsis_origin, p_op.color, msdf);
			}
			if (!p_op.stroke_first && p_op.x().glyph_to < 0) {
				draw_stroke_of(ellipsis, ellipsis_origin, false);
			}
			TS->free_rid(ellipsis);
		}
	}
	if (scaled) {
		rs_text->canvas_item_add_set_transform(run, Transform2D());
	}
	if (!do_rest || p_op.text_part == 3) {
		return;
	}
	_draw_emphasis(box, frag, style, run, p_op.color, fx_states);
	if (style && (style->text_decoration_line != 0 || style->decorations_above.is_valid()) && frag.rect.size.x > 0.0f) {
		RenderingServer *rs = RenderingServer::get_singleton();
		// With glyphs not shown yet (a typewriter) the lines run under the shown ones only.
		Vector<Vector2> spans; // x and width
		if (fx_states && !fx_all_visible) {
			const int count = (int)TS->shaped_text_get_glyph_count(frag.shaped);
			const Glyph *glyphs = TS->shaped_text_get_glyphs(frag.shaped);
			const float ratio = base_transform.columns[0].x;
			float run_start = 0.0f, ofs_x = 0.0f;
			bool open = false;
			for (int i = 0; i < count && i < fx_count; i++) {
				const float advance = glyphs[i].advance * (float)MAX(1, (int)glyphs[i].repeat);
				const bool shown = fx_states[i].visible && !(glyphs[i].flags & TextServer::GRAPHEME_IS_VIRTUAL);
				if (shown && !open) {
					run_start = ofs_x;
					open = true;
				} else if (!shown && open) {
					spans.push_back(Vector2(origin.x + run_start * ratio, (ofs_x - run_start) * ratio));
					open = false;
				}
				ofs_x += advance;
			}
			if (open) {
				spans.push_back(Vector2(origin.x + run_start * ratio, (ofs_x - run_start) * ratio));
			}
		} else {
			spans.push_back(Vector2(frag.rect.position.x, frag.rect.size.x));
		}
		LocalVector<TextDecoration> decorations;
		_text_decorations(box, style, decorations);
		for (const TextDecoration &deco : decorations) {
			const DecorationMetrics metrics(frag.shaped, deco.font_size);
			float thickness = MAX(MAX(1.0f, metrics.underline_thickness), Math::floor(0.1f * deco.font_size)); // (Chrome's lines are a tenth of the font size)
			if (deco.thickness.kind == Length::FIXED && deco.thickness.px > 0.0f) {
				thickness = deco.thickness.px;
			}
			const float ascent = metrics.ascent;
			const Color color = deco.color;
			for (const Vector2 &span : spans) {
				const float x = span.x, w = span.y;
				if (deco.line & TEXT_DECORATION_UNDERLINE) {
					float top = frag.baseline + metrics.underline_position - thickness * 0.5f;
					if (deco.underline_offset.kind == Length::FIXED || (deco.underline_position & TEXT_UNDERLINE_UNDER)) {
						// text-underline-offset is the distance of the line's top edge from the baseline (from the bottom of the em box with
						// `under`); `under` alone puts the line below the descent.
						const float under_base = (deco.underline_position & TEXT_UNDERLINE_UNDER) ? Math::floor(0.2f * deco.font_size + 0.9f) : 0.0f;
						const float offset = deco.underline_offset.kind == Length::FIXED ? deco.underline_offset.resolve(deco.font_size) : 0.0f;
						top = frag.baseline + under_base + offset;
					}
					// On a whole pixel, as in Chrome: the pieces of one line under text of several sizes then meet.
					rs->canvas_item_add_rect(run, Rect2(x, Math::round(top), w, thickness), color);
				}
				if (deco.line & TEXT_DECORATION_OVERLINE) {
					rs->canvas_item_add_rect(run, Rect2(x, frag.baseline - ascent, w, thickness), color);
				}
				if (deco.line & TEXT_DECORATION_LINE_THROUGH) {
					rs->canvas_item_add_rect(run, Rect2(x, frag.baseline - ascent * 0.32f - thickness * 0.5f, w, thickness), color);
				}
			}
		}
	}
}

// Everything a draw op puts on the canvas, and nothing else (no box ids, no list positions), so that the key of a run of ops
// stays the same when the ops around it come and go.
// An op that points at nothing outside itself has a key that depends on the op, its box and the box's text alone: it stays the same while the
// box does, which is what lets the display list hand the op on to the next build with its key (PaintCache).
static bool hash_is_portable(const PaintOp &p_op) {
	switch (p_op.type) {
		case PAINT_BOX:
		case PAINT_SHADOW:
		case PAINT_TEXT:
		case PAINT_PUSH_CLIP:
		case PAINT_POP_CLIP:
		case PAINT_PUSH_LAYER:
		case PAINT_POP_LAYER:
			return p_op.gradient_index < 0 && p_op.resource_index < 0 && p_op.x().filter_index < 0 && p_op.x().viewport_index < 0 && p_op.x().polygon_index < 0 && p_op.x().mask_index < 0 && p_op.x().fx_begin < 0;
		default:
			return false;
	}
}

uint64_t CanvasPainter::_hash_op(const PaintOp &p_op) const {
	if (p_op.paint_hash != 0) {
		return p_op.paint_hash;
	}
	const uint64_t h = _hash_op_compute(p_op);
	if (hash_is_portable(p_op)) {
		p_op.paint_hash = h ? h : 1;
	}
	return h;
}

uint64_t CanvasPainter::_hash_op_compute(const PaintOp &p_op) const {
	uint64_t h = hmix(0x51ED270B0A5D4C3BULL, (uint64_t)p_op.type);
	switch (p_op.type) {
		case PAINT_BOX:
		case PAINT_OUTLINE:
		case PAINT_FOCUS_RING:
			h = hbytes(h, &p_op.shape, sizeof(RoundedRect));
			h = hbytes(h, &p_op.color, sizeof(Color));
			h = hbytes(h, p_op.border_widths, sizeof(p_op.border_widths));
			h = hbytes(h, p_op.border_colors, sizeof(p_op.border_colors));
			h = hbytes(h, p_op.border_styles, sizeof(p_op.border_styles));
			break;
		case PAINT_SHADOW:
			h = hbytes(h, &p_op.shape, sizeof(RoundedRect));
			h = hshadow(h, p_op.x().shadow);
			break;
		case PAINT_GRADIENT:
			h = hbytes(h, &p_op.shape, sizeof(RoundedRect));
			h = hbytes(h, &p_op.src_rect, sizeof(Rect2));
			h = hmix(h, p_op.repeat_flags);
			h = hbytes(h, &p_op.color, sizeof(Color));
			if (list && p_op.gradient_index >= 0 && p_op.gradient_index < _gradients().size()) {
				h = hgradient(h, _gradients()[p_op.gradient_index]);
			}
			break;
		case PAINT_IMAGE:
			h = hbytes(h, &p_op.shape.rect, sizeof(Rect2));
			h = hbytes(h, &p_op.src_rect, sizeof(Rect2));
			h = hbytes(h, &p_op.color, sizeof(Color));
			h = hmix(h, p_op.texture.get_id());
			h = hmix(h, (p_op.nearest ? 1 : 0) | (p_op.clip_uv ? 2 : 0) | (p_op.silhouette ? 4 : 0));
			break;
		case PAINT_STYLEBOX:
			h = hbytes(h, &p_op.shape.rect, sizeof(Rect2));
			if (list && p_op.resource_index >= 0 && p_op.resource_index < _styleboxes().size() && _styleboxes()[p_op.resource_index].is_valid()) {
				h = hmix(hmix(h, (uint64_t)_styleboxes()[p_op.resource_index]->get_instance_id()), html_ui_stylebox_serial() + _element_draw_serial(_styleboxes()[p_op.resource_index].ptr()));
			}
			break;
		case PAINT_TEXT: {
			h = hbytes(h, &p_op.color, sizeof(Color));
			h = hmix(h, p_op.text_msdf ? 1 : 0);
			if (p_op.text_part == 3) {
				h = hfloat(hfloat(hmix(h, 0x7E55AD03ULL), p_op.x().text_shift.x), p_op.x().text_shift.y);
			}
			if (p_op.x().fx_begin >= 0 && list && p_op.x().fx_count > 0 && p_op.x().fx_begin + p_op.x().fx_count <= _glyph_fx().size()) {
				// What a typewriter or text effects made of each glyph: a run is recorded again only when one of them changed.
				h = hmix(h, 0xF7C0DE00ULL + (uint64_t)p_op.x().fx_count);
				for (int i = 0; i < p_op.x().fx_count; i++) {
					const GlyphFx &g = _glyph_fx()[p_op.x().fx_begin + i];
					h = hmix(h, g.visible ? 1 : 0);
					if (g.visible) {
						h = hfloat(hfloat(hfloat(hfloat(hfloat(h, g.dx), g.dy), g.rotation), g.sx), g.sy);
						h = hbytes(h, &g.tint, sizeof(Color));
						h = hmix(h, g.replace_rgb ? 1 : 0);
					}
				}
			}
			if (p_op.x().stroke_width > 0.0f) {
				h = hfloat(h, p_op.x().stroke_width);
				h = hbytes(h, &p_op.x().stroke_color, sizeof(Color));
				h = hmix(h, (p_op.stroke_first ? 0x57F1 : 0x57F2) + ((uint64_t)p_op.text_part << 16));
				h = hmix(h, ((uint64_t)(uint32_t)p_op.x().glyph_from << 32) | (uint32_t)p_op.x().glyph_to);
			}
			if (!tree || p_op.box >= (BoxId)tree->boxes.size()) {
				break;
			}
			const Box &box = tree->boxes[p_op.box];
			if (p_op.text_fragment < 0 || p_op.text_fragment >= box.text_fragments.size()) {
				break;
			}
			const TextFragment &frag = box.text_fragments[p_op.text_fragment];
			h = hbytes(h, &frag.rect, sizeof(Rect2));
			h = hfloat(h, frag.baseline);
			h = hfloat(h, frag.inset());
			h = hmix(h, frag.ellipsis ? 1 : 0);
			if (frag.flow != 0) {
				h = hmix(h, (uint64_t)frag.flow | (frag.central ? 0x100 : 0) | (frag.baseline_x ? 0x200 : 0) | ((uint64_t)frag.orientation << 12));
				h = hfloat(h, frag.alpha_baseline());
			}
			// The glyphs themselves, not the shaped text's RID: a layout from scratch makes every RID new and draws the same.
			if (frag.shaped.is_valid()) {
				TextServer *ts = TS.ptr(); // (TS counts a reference each time)
				const Glyph *glyphs = ts->shaped_text_get_glyphs(frag.shaped);
				const int64_t glyph_count = ts->shaped_text_get_glyph_count(frag.shaped);
				for (int64_t g = 0; g < glyph_count; g++) {
					const Glyph &gl = glyphs[g];
					h = hmix(h, (uint64_t)(uint32_t)gl.index | ((uint64_t)(uint32_t)gl.count << 32));
					h = hmix(h, gl.font_rid.get_id());
					h = hmix(h, (uint64_t)(uint32_t)gl.font_size | ((uint64_t)(uint32_t)gl.repeat << 32));
					h = hmix(h, (uint64_t)gl.flags);
					h = hfloat(hfloat(hfloat(h, gl.advance), gl.x_off), gl.y_off);
				}
			}
			if (const ComputedStyle *style = frag.style() ? frag.style() : box.style) {
				h = hfloat(h, style->letter_spacing);
				h = hfloat(h, style->inherited_text().word_spacing);
				for (const Shadow &sh : style->inherited_text().text_shadow) {
					h = hshadow(h, sh);
				}
				h = _hash_decorations(h, box, style);
			}
		} break;
		case PAINT_PUSH_CLIP:
			h = hbytes(h, &p_op.shape, sizeof(RoundedRect));
			h = hmix(h, p_op.force_mask ? 0xF0CE : 0);
			if (list && p_op.x().polygon_index >= 0 && p_op.x().polygon_index < _polygons().size()) {
				const PolygonSpec &poly = _polygons()[p_op.x().polygon_index];
				h = hmix(h, poly.evenodd ? 0xE0E0 : 0xB0B0);
				for (const Vector2 &v : poly.points) {
					h = hfloat(hfloat(h, v.x), v.y);
				}
			}
			break;
		case PAINT_SHADER_IMAGE:
			// Which shader, and where: its uniforms change the item, not the key (MaterialSpec::params_hash is the spec's `extra`).
			h = hbytes(h, &p_op.shape.rect, sizeof(Rect2));
			if (list && p_op.resource_index >= 0 && p_op.resource_index < _materials().size()) {
				const Ref<ShaderMaterial> &mat = _materials()[p_op.resource_index].material;
				h = hmix(h, mat.is_valid() && mat->get_shader().is_valid() ? mat->get_shader()->get_rid().get_id() : 0);
			}
			break;
		case PAINT_BACKDROP_FILTER:
			// Its params change the item, not the key (FilterSpec::hash is the spec's `extra`); only the shader's variant is structural.
			h = hmix(h, list && p_op.x().filter_index >= 0 && p_op.x().filter_index < _filters().size() && _filters()[p_op.x().filter_index].mipmaps ? 2 : 1);
			break;
		case PAINT_PUSH_LAYER:
			if (p_op.x().viewport_index >= 0) {
				// Its rect, transform, opacity and blend mode change the layer's items, not the key (ViewportSpec::hash is the spec's `extra`).
				if (list && p_op.x().viewport_index < _viewports().size()) {
					const ViewportSpec &vs = _viewports()[p_op.x().viewport_index];
					if (!vs.stages.is_empty()) {
						// A chain of steps, each a group of its own: their kinds and shaders are the structure.
						h = hmix(h, 0x71E3D05 + vs.stages.size());
						for (const ViewportStage &st : vs.stages) {
							if (st.filter >= 0 && st.filter < _filters().size()) {
								h = hmix(h, _filters()[st.filter].mipmaps ? 2 : 1);
							} else if (st.material >= 0 && st.material < _materials().size()) {
								const Ref<ShaderMaterial> &mat = _materials()[st.material].material;
								h = hmix(h, mat.is_valid() && mat->get_shader().is_valid() ? 3 + mat->get_shader()->get_rid().get_id() : 3);
							}
						}
						break;
					}
					if (vs.filter >= 0 && vs.filter < _filters().size()) {
						h = hmix(h, _filters()[vs.filter].mipmaps ? 0x71E3D03 : 0x71E3D02); // a filter group around the picture
						break;
					}
				}
				if (list && p_op.x().viewport_index < _viewports().size() && !_viewports()[p_op.x().viewport_index].projected && _viewports()[p_op.x().viewport_index].blend == 0) {
					h = hmix(h, 0x71E3D04); // drawn as a picture over what is there, not by the blend shader
					break;
				}
				if (list && p_op.x().viewport_index < _viewports().size() && _viewports()[p_op.x().viewport_index].share_user) {
					h = hmix(h, 0x71E3D08); // a piece of a cut plane that draws another piece's picture
					break;
				}
				h = hmix(h, list && p_op.x().viewport_index < _viewports().size() && _viewports()[p_op.x().viewport_index].projected ? (_viewports()[p_op.x().viewport_index].blend != 0 ? 0x71E3D07 : 0x71E3D01) : 0x71E3D00);
				break;
			}
			if (list && p_op.x().mask_index >= 0 && p_op.x().mask_index < _masks().size()) {
				// A mask layer: the structure of its mask (what it reads), not its geometry (MaskSpec::hash is the spec's `extra`), and not the
				// transform or the opacity, which are the node's params.
				const MaskSpec &mask = _masks()[p_op.x().mask_index];
				h = hmix(h, 0x3A5C0000ULL + mask.layers.size());
				h = hfloat(h, p_op.x().ancestor_alpha);
				for (const MaskLayerSpec &l : mask.layers) {
					h = hmix(h, (uint64_t)l.kind | ((uint64_t)l.composite << 8) | ((uint64_t)(l.luminance ? 1 : 0) << 16));
					h = hmix(h, l.texture.get_id());
				}
				break;
			}
			if (list && p_op.x().filter_index >= 0 && p_op.x().filter_index < _filters().size()) {
				// A filter layer is keyed on all of it but the filter's own params (FilterSpec::hash is the spec's `extra`).
				h = hfloat(h, p_op.x().opacity);
				h = hbytes(h, &p_op.x().transform, sizeof(Transform2D));
				h = hfloat(h, p_op.x().ancestor_alpha);
				h = hmix(h, _filters()[p_op.x().filter_index].mipmaps ? 0xF117E02 : 0xF117E01);
				break;
			}
			if (p_op.resource_index >= 0 && list && p_op.resource_index < _materials().size()) {
				// -godot-material: the key holds everything; nothing of such a layer moves in place.
				h = hfloat(h, p_op.x().opacity);
				h = hbytes(h, &p_op.x().transform, sizeof(Transform2D));
				if (p_op.x().ancestor_alpha != 1.0f) {
					h = hfloat(h, p_op.x().ancestor_alpha);
				}
				const Ref<ShaderMaterial> &mat = _materials()[p_op.resource_index].material;
				h = hmix(h, mat.is_valid() ? (uint64_t)mat->get_instance_id() : 0);
				h = hmix(h, mat.is_valid() && mat->get_shader().is_valid() ? mat->get_shader()->get_rid().get_id() : 0);
				h = hbytes(h, &p_op.shape.rect, sizeof(Rect2));
				break;
			}
			// Only whether it is a group-opacity layer: the transform and the exact opacity are the node's params, so scrolling
			// or animating a layer moves its item and keeps everything recorded below it.
			h = hmix(h, p_op.x().opacity < 1.0f ? (p_op.group_opacity ? 2 : 1) : 0);
			break;
		default:
			break;
	}
	return h;
}

// What a box or a shadow puts on the canvas apart from the numbers of its op row: the rectangles of its quads. A run's key is made of
// these, and what the rows hold goes into the run's `rows` key, so a box that only changes colour (or a radius, or a border colour) is a
// run with the same commands and other rows (_rewrite_rows()). Other ops have no rows: their key is p_full, all of them. p_interior is
// the interior of a box whose run draws only its ring (_box_interior()).
uint64_t CanvasPainter::_hash_op_commands(const PaintOp &p_op, uint64_t p_full, const Rect2 *p_interior) const {
	uint64_t h = hmix(0xC0DD5ULL, (uint64_t)p_op.type);
	switch (p_op.type) {
		case PAINT_BOX:
		case PAINT_OUTLINE:
		case PAINT_FOCUS_RING: {
			const Rect2 r = snap_box_rect(p_op.shape.rect);
			h = hbytes(h, &r, sizeof(Rect2));
			if (p_interior) {
				h = hbytes(h, p_interior, sizeof(Rect2));
				h = hfloat(h, render_scale);
			}
			Rect2 inside;
			if (_box_hollow(p_op, inside)) {
				h = hfloat(hbytes(hmix(h, HOLLOW_BOX), &inside, sizeof(Rect2)), render_scale);
			}
			return h;
		}
		case PAINT_SHADOW: {
			// The row exists, and the quad has its size, as the shadow's colour is visible and its shape and offsets say.
			const Shadow &sh = p_op.x().shadow;
			h = hbytes(h, &p_op.shape.rect, sizeof(Rect2));
			h = hbytes(h, p_op.shape.radii, 4 * sizeof(Vector2)); // the frame an outer shadow is drawn as depends on them (_shadow_hole())
			h = hmix(h, (sh.color.a > 0.0f ? 1 : 0) | (sh.inset ? 2 : 0));
			h = hfloat(hfloat(hfloat(hfloat(h, sh.offset_x), sh.offset_y), sh.blur), sh.spread);
			return h;
		}
		default:
			return p_full;
	}
}

// Finds the ops that change from one replay to the next. The display list takes an op it did not rebuild from the last list with its hash
// (PaintOp::paint_hash), so only an op the display list built anew is hashed here and compared with what the same place of the same box
// drew last time. An op that differed is "hot" (PaintOp::paint_hot is this replay's number) for HOT_QUIET replays, and _build_specs() cuts
// the runs around it: a text that changes every frame then sits in a run of its own, and its neighbours keep theirs.
void CanvasPainter::_track_ops() {
	const int n = _op_count();
	replay_serial++;
	op_hot.resize(n);
	for (int i = 0; i < n; i++) {
		op_hot[i] = 0;
	}
	if (!hot_cuts_enabled || !root) {
		return; // the first replay of a page records everything anyway: what it would remember of every op is not worth its time
	}
	if ((int)op_track.size() > n * 2 + 1024) { // (an entry for each op it saw change, so about one per op: twice that is churn)
		op_track.clear(); // the page moved on: what it remembers is not worth keeping
	}
	uint64_t prev_base = 0;
	int ordinal = 0;
	int hot_total = 0;
	uint32_t prev_hot = 0;
	for (int i = 0; i < n; i++) {
		if (using_chunk_ops && !old_unchanged.is_empty()) {
			// Only ops outside buckets are cut by heat, and these stay in the one they are in.
			const BoxId cid = chunk_ops[i].chunk->box;
			const int32_t bid = cid < chunk_to_bucket.size() ? chunk_to_bucket[cid] : -1;
			if (bid >= 0 && (uint32_t)bid < old_unchanged.size() && old_unchanged[bid]) {
				continue;
			}
		}
		_select_tables(i);
		const PaintOp &op = _op_at(i);
		switch (op.type) {
			case PAINT_BOX:
			case PAINT_SHADOW:
			case PAINT_GRADIENT:
			case PAINT_IMAGE:
			case PAINT_TEXT:
			case PAINT_OUTLINE:
			case PAINT_FOCUS_RING:
			case PAINT_STYLEBOX:
				break;
			default:
				continue;
		}
		// A box is made again when its text or its content changes (layout rebuilds the subtree): the DOM node it paints stays.
		uint64_t owner = (uint64_t)op.box | (1ULL << 40);
		if (op.box != INVALID_BOX && (uint32_t)op.box < tree->boxes.size() && tree->boxes[op.box].node != INVALID_NODE) {
			owner = (uint64_t)tree->boxes[op.box].node;
		}
		const uint64_t base = hmix(hmix(0x7AC4ULL, owner), (uint64_t)op.type | ((uint64_t)(uint32_t)op.text_fragment << 8));
		ordinal = base == prev_base ? ordinal + 1 : 0;
		prev_base = base;
		if (op.paint_hash == 0) {
			uint64_t h = _hash_op(op);
			if ((op.type == PAINT_BOX || op.type == PAINT_OUTLINE || op.type == PAINT_FOCUS_RING || op.type == PAINT_SHADOW) && !_fill_eligible(op)) {
				h = _hash_op_commands(op, h, nullptr); // a change of rows alone is no reason to cut the run (_rewrite_rows())
			}
			const uint64_t id = hmix(base, (uint64_t)ordinal);
			OpTrack *t = op_track.getptr(id);
			if (!t) {
				OpTrack fresh;
				fresh.hash = h;
				op_track.insert(id, fresh);
				op.paint_hot = 0;
			} else {
				if (t->hash != h) {
					t->hash = h;
					t->changed = replay_serial;
				}
				op.paint_hot = t->changed;
			}
		}
		const bool hot = op.paint_hot != 0 && replay_serial - op.paint_hot <= HOT_QUIET;
		// The hot ops of one DOM node that follow each other (the lines of a paragraph) share a run.
		const uint32_t hot_id = hot ? (uint32_t)((owner * 0x9E3779B97F4A7C15ULL) >> 33) | 1 : 0;
		op_hot[i] = hot_id;
		hot_total += (hot_id != 0 && hot_id != prev_hot) ? 1 : 0;
		prev_hot = hot_id;
	}
	// Each group of hot ops gets a run of its own, so the bound is on how many groups there are: ops that change in too many places (an
	// animation of everything) gain nothing from cuts, which would only add items. Once off, the cuts come back when under half the bound.
	cuts_off = cuts_off ? hot_total > HOT_OPS_MAX / 2 : hot_total > HOT_OPS_MAX;
	if (cuts_off) {
		for (int i = 0; i < n; i++) {
			op_hot[i] = 0;
		}
	}
}

// The rows a run of ops can need at most (a gradient takes two, and one more for the page boundary it may not straddle).
int CanvasPainter::_run_rows(int p_begin, int p_end) const {
	int rows = 0;
	for (int i = p_begin; i < p_end; i++) {
		switch (_op_at(i).type) {
			case PAINT_BOX:
			case PAINT_SHADOW:
			case PAINT_OUTLINE:
			case PAINT_FOCUS_RING:
				rows += 1;
				break;
			case PAINT_GRADIENT:
				rows += 3;
				break;
			default:
				break;
		}
	}
	return rows;
}

uint64_t CanvasPainter::_rows_digest(int p_start, int p_count) const {
	uint64_t h = 0xD16E57ULL;
	const int width = 64 * tex_pages;
	const float *base = reinterpret_cast<const float *>(ops_bytes.ptr());
	for (int r = p_start; r < p_start + p_count; r++) {
		const float *row = base + (size_t)(r % tex_rows) * width + (size_t)(r / tex_rows) * 64;
		bool zero = true;
		for (int i = 0; i < 64 && zero; i++) {
			zero = row[i] == 0.0f && !Math::is_nan(row[i]);
		}
		if (!zero) { // Padding rows (a gradient that may not straddle a page) are zero, wherever they fall.
			h = hbytes(h, row, 64 * sizeof(float));
		}
	}
	return h;
}

uint64_t CanvasPainter::_fold_digest(const Node *p_node) const {
	uint64_t h = hmix((uint64_t)p_node->kind + 1, p_node->digest);
	h = hmix(h, (uint64_t)p_node->children.size());
	for (const Node *child : p_node->children) {
		h = hmix(h, _fold_digest(child));
	}
	return h;
}

uint64_t CanvasPainter::get_recorded_digest() const {
	return root ? _fold_digest(root) : 0;
}

bool CanvasPainter::_check_node(const Node *p_node, LocalVector<int> &r_owner, int p_depth, String &r_error) const {
	if (p_node->row_count > 0) {
		if (p_node->row_start < 0 || p_node->row_start + p_node->row_count > (int)row_used.size()) {
			r_error = "a node's rows lie outside the texture";
			return false;
		}
		for (int r = p_node->row_start; r < p_node->row_start + p_node->row_count; r++) {
			if (!row_used[r]) {
				r_error = vformat("row %d of a node is not marked used", r);
				return false;
			}
			if (r_owner[r]) {
				r_error = vformat("row %d is owned twice", r);
				return false;
			}
			r_owner[r] = 1;
		}
		if (record_digest && p_node->rows_digest != _rows_digest(p_node->row_start, p_node->row_count)) {
			r_error = vformat("the rows %d..%d changed after their node was recorded", p_node->row_start, p_node->row_start + p_node->row_count - 1);
			return false;
		}
	}
	int k = 0;
	for (const Node *child : p_node->children) {
		if (child->index != k) {
			r_error = vformat("a child has draw index %d, expected %d", child->index, k);
			return false;
		}
		k++;
		if (!_check_node(child, r_owner, p_depth + 1, r_error)) {
			return false;
		}
	}
	return true;
}

bool CanvasPainter::check_integrity(String &r_error) const {
	if (!root) {
		return true;
	}
	LocalVector<int> owner;
	owner.resize(row_used.size());
	for (uint32_t i = 0; i < owner.size(); i++) {
		owner[i] = 0;
	}
	if (!_check_node(root, owner, 0, r_error)) {
		return false;
	}
	for (uint32_t i = 0; i < owner.size(); i++) {
		if (row_used[i] && !owner[i]) {
			r_error = vformat("row %d is marked used and no node owns it", (int)i);
			return false;
		}
	}
	if (chunk_map_valid && list) {
		// A layer that moves in place (_patch_chunk_layer()) holds what its chunk says now.
		for (const ChunkLayer &cl : chunk_layers) {
			const DisplayChunk *c = cl.node && cl.chunk < list->chunks.size() ? list->chunks[cl.chunk] : nullptr;
			if (c && !c->ops.is_empty() && c->ops[0].type == PAINT_PUSH_LAYER && cl.node->params != _layer_params(c->ops[0])) {
				r_error = vformat("the layer of chunk %d holds the transform and opacity it had before", (int)cl.chunk);
				return false;
			}
		}
	}
	return true;
}

// ---- Recording

void CanvasPainter::_begin_record(RID p_item, int p_start, int p_count) {
	stack.clear();
	Level lv;
	lv.item = p_item;
	lv.run = p_item;
	lv.draws_on_item = true;
	stack.push_back(lv);
	next_row = p_start;
	row_limit = p_start + p_count;
	cur_digest = 0xC0FFEEULL;
}

// Gives back the rows the node did not use and, for the tests, digests what it recorded.
void CanvasPainter::_end_record(Node *p_node) {
	const int used = next_row - p_node->row_start;
	if (used < p_node->row_count) {
		_free_range(p_node->row_start + used, p_node->row_count - used);
		p_node->row_count = used;
	}
	if (record_digest) {
		p_node->cmd_digest = cur_digest;
		p_node->rows_digest = _rows_digest(p_node->row_start, p_node->row_count);
		p_node->digest = hmix(cur_digest, p_node->rows_digest);
	}
	stack.clear();
}

// A plain rectangle that covers a good part of the screen (a page or panel background) costs far more through the painter's shader than
// the engine's own rectangle does: that shader holds every border, dash and corner case, so the card runs it at low occupancy over
// every pixel (a full 1080p page background was 0.27 ms of GPU, the Control version of the page 0.12 ms in all). Such a box is drawn
// as a rectangle of the default canvas shader instead, when that gives the same pixels: no corner, no border, and every edge on a
// whole device pixel (the engine's rectangle has no anti-aliased edge), and not inside a layer, whose transform could move the edges.
bool CanvasPainter::_fill_eligible(const PaintOp &p_op) const {
	if (p_op.type != PAINT_BOX || p_op.color.a <= 0.0f || p_op.shape.is_rounded()) {
		return false;
	}
	for (int i = 0; i < 4; i++) {
		if (p_op.border_widths[i] > 0.0f) {
			return false;
		}
	}
	const Rect2 r = snap_box_rect(p_op.shape.rect);
	if (r.size.x * r.size.y < FILL_MIN_AREA) {
		return false;
	}
	const float edges[4] = { (float)r.position.x, (float)r.position.y, (float)(r.position.x + r.size.x), (float)(r.position.y + r.size.y) };
	for (int i = 0; i < 4; i++) {
		const float d = edges[i] * render_scale;
		if (Math::abs(d - Math::round(d)) > 0.002f) {
			return false;
		}
	}
	return true;
}

// The part of a box that is its plain background, as a rectangle on whole device pixels: inside every corner's curve and the borders, plus a
// pixel where a curve or a border begins, so that no pixel of it has an anti-aliased edge or a border in it. The
// painter draws that part as a rectangle of the default canvas shader and its shader only the ring around it (the signed distances cost
// 3.5 times a plain rectangle a pixel, and a box is mostly interior). The interior is chosen, so it snaps even where the box does not.
// False for a box too small to be worth four more quads.
bool CanvasPainter::_box_interior(const PaintOp &p_op, Rect2 &r_interior) const {
	return split_boxes && p_op.type == PAINT_BOX && p_op.color.a > 0.0f && _box_inside(p_op, r_interior);
}

// The same part of a box that is only a border: there is nothing in it to draw, so the box is its ring alone (_draw_run_box()). A frame laid
// over a picture otherwise runs the painter's shader for every pixel of the picture (task 1214).
bool CanvasPainter::_box_hollow(const PaintOp &p_op, Rect2 &r_inside) const {
	const float *bw = p_op.border_widths;
	return split_boxes && p_op.type == PAINT_BOX && p_op.color.a <= 0.0f && MAX(MAX(bw[0], bw[1]), MAX(bw[2], bw[3])) > 0.0f && _box_inside(p_op, r_inside);
}

bool CanvasPainter::_box_inside(const PaintOp &p_op, Rect2 &r_interior) const {
	const Rect2 r = snap_box_rect(p_op.shape.rect);
	if (r.size.x <= 0.0f || r.size.y <= 0.0f) {
		return false;
	}
	const Vector2 *rad = p_op.shape.radii; // top left, top right, bottom right, bottom left
	const float *bw = p_op.border_widths; // top, right, bottom, left
	// A corner of the interior may lie on the curve of the corner's ellipse, which is 1 - 1 / sqrt(2) of the radius from the box's corner on
	// both axes; the curve of the inner edge of the border is the same with the radius less the border's width, from the border's corner.
	static const float K = 0.2929f;
	auto corner = [&](float p_radius, float p_border) { return p_border + K * MAX(p_radius - p_border, 0.0f); };
	const float left = MAX(bw[3], MAX(corner(rad[0].x, bw[3]), corner(rad[3].x, bw[3])));
	const float top = MAX(bw[0], MAX(corner(rad[0].y, bw[0]), corner(rad[1].y, bw[0])));
	const float right = MAX(bw[1], MAX(corner(rad[1].x, bw[1]), corner(rad[2].x, bw[1])));
	const float bottom = MAX(bw[2], MAX(corner(rad[2].y, bw[2]), corner(rad[3].y, bw[2])));
	const float s = MAX(render_scale, 0.1f);
	const float x0 = Math::ceil((r.position.x + left) * s - 0.002f) + (left > 0.0f ? 1.0f : 0.0f);
	const float y0 = Math::ceil((r.position.y + top) * s - 0.002f) + (top > 0.0f ? 1.0f : 0.0f);
	const float x1 = Math::floor((r.position.x + r.size.x - right) * s + 0.002f) - (right > 0.0f ? 1.0f : 0.0f);
	const float y1 = Math::floor((r.position.y + r.size.y - bottom) * s + 0.002f) - (bottom > 0.0f ? 1.0f : 0.0f);
	if (x1 <= x0 || y1 <= y0 || (x1 - x0) * (y1 - y0) < INTERIOR_MIN_AREA * s * s) {
		return false;
	}
	r_interior = Rect2(x0 / s, y0 / s, (x1 - x0) / s, (y1 - y0) / s);
	return true;
}

// True when the interiors of the ops are too small, all together, to be drawn apart (LONE_INTERIOR_AREA).
bool CanvasPainter::_draws_whole(const DisplayChunk *p_chunk, uint32_t p_begin, uint32_t p_end) const {
	float area = 0.0f;
	for (uint32_t i = p_begin; i < p_end; i++) {
		Rect2 inner;
		if (_box_interior(p_chunk->ops[i], inner)) {
			area += inner.get_area();
		}
	}
	return area < LONE_INTERIOR_AREA;
}

// The rectangle that holds everything an op draws, for deciding whether a later interior may be drawn before it. False when it cannot be
// bounded cheaply (outlines, styleboxes, text with strokes, shadows or effects, vertical text). Ops that draw nothing give an empty rect.
bool CanvasPainter::_ink_bounds(const PaintOp &p_op, Rect2 &r_bounds) const {
	r_bounds = Rect2();
	switch (p_op.type) {
		case PAINT_SLOT:
			return true;
		case PAINT_BOX:
			r_bounds = snap_box_rect(p_op.shape.rect).grow(1.0f);
			return true;
		case PAINT_SHADOW:
		case PAINT_GRADIENT:
		case PAINT_IMAGE:
			r_bounds = paint_op_bounds(*tree, p_op).grow(2.0f);
			return true;
		case PAINT_TEXT: {
			if (p_op.x().stroke_width > 0.0f || p_op.x().fx_count != 0 || p_op.box == INVALID_BOX || (uint32_t)p_op.box >= tree->boxes.size()) {
				return false;
			}
			const Box &box = tree->boxes[p_op.box];
			if (p_op.text_fragment < 0 || p_op.text_fragment >= box.text_fragments.size()) {
				return false;
			}
			const TextFragment &frag = box.text_fragments[p_op.text_fragment];
			const ComputedStyle *style = frag.style() ? frag.style() : box.style;
			if (frag.flow != FRAME_H || !style || !style->inherited_text().text_shadow.is_empty()) {
				return false;
			}
			r_bounds = frag.rect.grow(2.0f + MAX(Math::abs(p_op.x().text_shift.x), Math::abs(p_op.x().text_shift.y))); // a glyph can reach a little past its line box (and a shadow's copy is moved)
			return true;
		}
		default:
			return false;
	}
}

// The pixels the glyphs of a line of plain text fill, as the text server draws them: a label that starts at the edge of its box is inside
// it, which the measures of its line cannot tell (they are padded, and a font's ascent and descent are more than most letters take).
// False when they cannot be told: an ellipsis, bitmap or colour fonts that are scaled.
bool CanvasPainter::_glyph_ink(const TextFragment &p_frag, Rect2 &r_ink) {
	TextServer *ts = TS.ptr(); // (TS counts a reference each time)
	const int count = ts->shaped_text_get_glyph_count(p_frag.shaped);
	if (count > 64 || ts->shaped_text_get_ellipsis_pos(p_frag.shaped) >= 0 || ts->shaped_text_get_trim_pos(p_frag.shaped) >= 0) {
		return false;
	}
	const float width = (float)ts->shaped_text_get_size(p_frag.shaped).x;
	if (width <= 1.0f) {
		return false;
	}
	// _draw_text() stretches a line about its start to the width it was laid out with, which is mostly a little less than the shaped one.
	float stretch = p_frag.rect.size.x / width;
	if (Math::abs(stretch - 1.0f) <= 0.0005f || Math::abs(stretch - 1.0f) >= 0.03f) {
		stretch = 1.0f; // (as there: more than that is not the rounding of the width)
	}
	if (!Thread::is_main_thread()) {
		return false; // (the cache is the main thread's)
	}
	if (!glyph_places) {
		glyph_places = memnew((HashMap<GlyphPlaceKey, Rect2, GlyphPlaceKey>));
	}
	HashMap<GlyphPlaceKey, Rect2, GlyphPlaceKey> &known = *glyph_places;
	static uint64_t fonts_seen = 0;
	if (known.size() > 4096 || fonts_seen != FontResolver::get_release_serial()) {
		known.clear();
		fonts_seen = FontResolver::get_release_serial();
	}
	const Glyph *glyphs = ts->shaped_text_get_glyphs(p_frag.shaped);
	const float start = p_frag.rect.position.x;
	Vector2 pen(start, p_frag.baseline);
	Rect2 ink;
	for (int i = 0; i < count; i++) {
		const Glyph &g = glyphs[i];
		if (!g.font_rid.is_valid()) {
			if (g.index != 0) {
				return false; // the box with the code of a letter no font has
			}
			pen.x += g.advance * g.repeat;
			continue;
		}
		GlyphPlaceKey key;
		key.font = g.font_rid.get_id();
		key.glyph = ((uint64_t)(uint32_t)g.font_size << 32) | (uint32_t)g.index;
		const Rect2 *place = known.getptr(key);
		if (!place) {
			Rect2 r;
			if (g.index != 0) {
				if (ts->font_get_fixed_size(g.font_rid) > 0 || ts->font_get_scale(g.font_rid, g.font_size) != 1.0) {
					r.size = Vector2(-1, -1);
				} else {
					const Vector2i size(g.font_size, 0);
					r = Rect2(ts->font_get_glyph_offset(g.font_rid, size, g.index), ts->font_get_glyph_size(g.font_rid, size, g.index));
					r = r.size.x > 2.0f && r.size.y > 2.0f ? r.grow(-1.0f) : Rect2(); // (the text server's picture has an empty pixel around)
				}
			}
			place = &known.insert(key, r)->value;
		}
		if (place->size.x < 0.0f) {
			return false;
		}
		for (int k = 0; k < g.repeat; k++) {
			if (place->has_area()) {
				Rect2 r = *place;
				const Vector2 at = pen + Vector2(g.x_off, g.y_off);
				r.position += at;
				r.position.x = start + (r.position.x - start) * stretch;
				r.size.x *= stretch;
				// Not on whole pixels: drawn from a picture made for the fraction, an eighth of a pixel off at most, or blended by the
				// stretch, which leaves the start of the line where it is.
				if (at.x != Math::floor(at.x) || (stretch != 1.0f && at.x != start)) {
					r = r.grow_individual(1.25f, 0.0f, 1.25f, 0.0f);
				}
				if (at.y != Math::floor(at.y)) { // (the text server rounds it down)
					r = r.grow_individual(0.0f, 1.0f, 0.0f, 1.0f);
				}
				ink = ink.has_area() ? ink.merge(r) : r;
			}
			pen.x += g.advance;
		}
	}
	r_ink = ink;
	return true;
}

// Everything an op can put on the canvas, padded for what it may reach past its box: what a scissor that is left off (CLIP_IDLE) would
// have had to cut. False when that cannot be told, which keeps the scissor. _ink_bounds() is not enough: a glyph may stand above its line
// box (a small line-height), and a blur's tail goes past the radius.
// A text that does not fit p_within by the measures of its line is bounded by its glyphs, when p_within is given.
bool CanvasPainter::_clip_ink(const PaintOp &p_op, Rect2 &r_ink, const Rect2 *p_within) const {
	r_ink = Rect2();
	switch (p_op.type) {
		case PAINT_SLOT:
			return true;
		case PAINT_BOX:
		case PAINT_GRADIENT:
		case PAINT_IMAGE: {
			const Rect2 r = paint_op_bounds(*tree, p_op);
			r_ink = r.has_area() ? snap_box_rect(r) : Rect2();
			return true;
		}
		case PAINT_SHADOW: {
			const Shadow &shadow = p_op.x().shadow;
			if (shadow.color.a <= 0.0f) {
				return true;
			}
			r_ink = snap_box_rect(p_op.shape.rect);
			if (!shadow.inset) {
				r_ink = r_ink.grow(MAX(0.0f, shadow.spread) + 1.5f * MAX(shadow.blur, 0.0f) + 1.5f);
				r_ink.position += Vector2(shadow.offset_x, shadow.offset_y);
			}
			return true;
		}
		case PAINT_TEXT: {
			if (p_op.x().stroke_width > 0.0f || p_op.x().fx_count != 0 || p_op.box == INVALID_BOX || (uint32_t)p_op.box >= tree->boxes.size()) {
				return false;
			}
			const Box &box = tree->boxes[p_op.box];
			if (p_op.text_fragment < 0 || p_op.text_fragment >= box.text_fragments.size()) {
				return false;
			}
			const TextFragment &frag = box.text_fragments[p_op.text_fragment];
			const ComputedStyle *style = frag.style() ? frag.style() : box.style;
			if (!style || frag.flow != FRAME_H || frag.ellipsis || frag.combined || !frag.shaped.is_valid() || !style->inherited_text().text_shadow.is_empty() ||
					style->text_decoration_line != 0 || style->decorations_above.is_valid() || style->text_stroke_width > 0.0f || !style->inherited_ui().godot_outline.is_none() ||
					style->inherited_text().text_emphasis_shape != 0 || !style->inherited_text().text_emphasis_string.is_empty()) {
				return false;
			}
			TextServer *ts = TS.ptr(); // (TS counts a reference each time)
			const float ascent = ts->shaped_text_get_ascent(frag.shaped);
			const float descent = ts->shaped_text_get_descent(frag.shaped);
			Rect2 r = frag.rect.merge(Rect2(frag.rect.position.x, frag.baseline - ascent, frag.rect.size.x, ascent + descent));
			const float lean = style->font_style == FONT_STYLE_NORMAL ? 0.0f : style->font_size * 0.3f;
			const float shift = MAX(Math::abs(p_op.x().text_shift.x), Math::abs(p_op.x().text_shift.y));
			r_ink = r.grow(1.0f + shift);
			r_ink.position.x -= lean;
			r_ink.size.x += 2.0f * lean;
			if (p_within && !_clip_holds(*p_within, r_ink) && !p_op.text_msdf && shift == 0.0f && frag.inset() == 0.0f && style->letter_spacing == 0.0f && style->inherited_text().word_spacing == 0.0f) {
				Rect2 glyphs;
				if (_glyph_ink(frag, glyphs)) {
					r_ink = glyphs;
				}
			}
			return true;
		}
		default:
			return false;
	}
}

bool CanvasPainter::_clip_holds(const Rect2 &p_clip, const Rect2 &p_ink) {
	return !p_ink.has_area() || snap_box_rect(p_clip).grow(0.01f).encloses(p_ink);
}

static void clip_corners(const RoundedRect &p_shape, Rect2 *r_corners) {
	const Rect2 rect = p_shape.rect;
	const Vector2 *r = p_shape.radii; // top left, top right, bottom right, bottom left
	r_corners[0] = Rect2(rect.position, r[0]);
	r_corners[1] = Rect2(Vector2(rect.position.x + rect.size.x - r[1].x, rect.position.y), r[1]);
	r_corners[2] = Rect2(Vector2(rect.position.x + rect.size.x - r[2].x, rect.position.y + rect.size.y - r[2].y), r[2]);
	r_corners[3] = Rect2(Vector2(rect.position.x, rect.position.y + rect.size.y - r[3].y), r[3]);
}

// The ink stays inside the rectangle of every clip in the hold and out of their rounded corners.
bool CanvasPainter::_hold_admits(const ClipHold &p_hold, const Rect2 &p_ink) {
	if (!_clip_holds(p_hold.rect, p_ink)) {
		return false;
	}
	for (const Rect2 &corner : p_hold.corners) {
		if (corner.has_area() && p_ink.has_area() && p_ink.intersects(corner)) {
			return false;
		}
	}
	return true;
}

// The hold inside one more clip that was left out.
CanvasPainter::ClipHold CanvasPainter::_hold_inside(const ClipHold *p_hold, const RoundedRect &p_shape) {
	ClipHold h;
	if (p_hold) {
		h = *p_hold;
		h.rect = h.rect.intersection(p_shape.rect);
	} else {
		h.rect = p_shape.rect;
	}
	if (p_shape.is_rounded()) {
		Rect2 corners[4];
		clip_corners(p_shape, corners);
		for (int i = 0; i < 4; i++) {
			if (corners[i].has_area()) {
				h.corners.push_back(corners[i]);
			}
		}
	}
	return h;
}

// The chunk as it is painted: without the idle clips of its box (a copy, made again when the chunk is), else the chunk itself.
const DisplayChunk *CanvasPainter::_chunk(const DisplayList &p_list, BoxId p_box) const {
	const DisplayChunk *c = p_box < p_list.chunks.size() ? p_list.chunks[p_box] : nullptr;
	if (c && !elided_chunks.is_empty()) {
		ElidedChunk *const *found = elided_chunks.getptr(p_box);
		if (found) {
			ElidedChunk *e = *found;
			if (e->source != c || e->source_version != c->version) {
				_filter_chunk(*e, c);
			}
			return &e->copy;
		}
	}
	return c;
}

void CanvasPainter::_filter_chunk(ElidedChunk &r_elided, const DisplayChunk *p_c) const {
	DisplayChunk &copy = r_elided.copy;
	r_elided.source = p_c;
	r_elided.source_version = p_c->version;
	copy.box = p_c->box;
	copy.parent_chunk = p_c->parent_chunk;
	copy.child_chunk_count = p_c->child_chunk_count;
	copy.mounted = p_c->mounted;
	copy.tables = p_c->tables; // shared: ElidedChunk takes it back before the copy is destroyed
	uint64_t version = hmix(p_c->version, 0x1D1EULL);
	for (uint32_t ordinal : r_elided.pushes) {
		version = hmix(version, ordinal);
	}
	copy.version = version | (1ULL << 63); // never that of the chunk as built
	copy.subtree_version = copy.version;
	copy.ops.clear();
	copy.items.clear();
	LocalVector<bool> open; // per clip open: left out
	uint32_t ordinal = 0;
	for (const ChunkItem &it : p_c->items) {
		if (it.kind != ChunkItem::OPS) {
			copy.items.push_back(it);
			continue;
		}
		const uint32_t begin = copy.ops.size();
		for (uint32_t i = it.begin; i < it.end; i++) {
			const PaintOp &op = p_c->ops[i];
			if (op.type == PAINT_PUSH_CLIP) {
				const bool out = r_elided.pushes.has(ordinal++);
				open.push_back(out);
				if (out) {
					continue;
				}
			} else if (op.type == PAINT_POP_CLIP && !open.is_empty()) {
				const bool out = open[open.size() - 1];
				open.resize(open.size() - 1);
				if (out) {
					continue;
				}
			}
			copy.ops.push_back(op);
		}
		if (copy.ops.size() > begin) {
			ChunkItem kept = it;
			kept.begin = begin;
			kept.end = copy.ops.size();
			copy.items.push_back(kept);
		}
	}
}

void CanvasPainter::_clear_elided() {
	for (const KeyValue<BoxId, ElidedChunk *> &kv : elided_chunks) {
		memdelete(kv.value);
	}
	elided_chunks.clear();
	clip_holds.clear();
}

// Notes the idle clips of the walk in chunk_ops (_find_square_clips()) as left out of their chunks. True when there is one.
bool CanvasPainter::_note_idle_clips() {
	const int n = _op_count();
	for (int i = 0; i < n; i++) {
		if (!(square_clips[i] & CLIP_IDLE) || _op_at(i).type != PAINT_PUSH_CLIP) {
			continue;
		}
		const ChunkOpRef &ref = chunk_ops[i];
		uint32_t ordinal = 0;
		for (uint32_t k = 0; k < ref.op_index; k++) {
			ordinal += ref.chunk->ops[k].type == PAINT_PUSH_CLIP ? 1 : 0;
		}
		ElidedChunk **found = elided_chunks.getptr(ref.chunk_id);
		ElidedChunk *e = found ? *found : nullptr;
		if (!e) {
			e = memnew(ElidedChunk);
			elided_chunks.insert(ref.chunk_id, e);
		}
		e->pushes.push_back(ordinal);
		e->shapes.push_back(_op_at(i).shape);
		elided_clips++;
	}
	return elided_clips > 0;
}

// The chunk of a box and the clips that were left out around and in it: what the chunks below must keep inside (clip_holds), and with
// p_check, whether what is in it still does. A real clip inside such a clip lies within it (_find_square_clips()), so nothing is asked
// of what is inside the real one. p_deep goes down into the chunks below, else only the chunk's own ops are looked at.
bool CanvasPainter::_check_clips(const DisplayList &p_list, BoxId p_box, const ClipHold *p_hold, bool p_check, bool p_deep) {
	const DisplayChunk *c = p_box < p_list.chunks.size() ? p_list.chunks[p_box] : nullptr;
	if (!c) {
		return !p_check;
	}
	ElidedChunk *const *found = elided_chunks.getptr(p_box);
	ElidedChunk *e = found ? *found : nullptr;
	struct HoldLevel {
		ClipHold hold;
		bool has = false;
	};
	HoldLevel outermost; // the first of the levels, which is all that most chunks have
	LocalVector<HoldLevel> levels; // the ones after it
	uint32_t depth = 0;
	HoldLevel cur;
	if (p_hold) {
		cur.hold = *p_hold;
		cur.has = true;
	}
	uint32_t ordinal = 0;
	uint32_t seen = 0;
	for (const ChunkItem &it : c->items) {
		if (it.kind == ChunkItem::CHILD) {
			if (!p_deep) {
				continue;
			}
			if (cur.has) {
				clip_holds.insert(it.begin, cur.hold);
			} else {
				clip_holds.erase(it.begin);
			}
			if (!_check_clips(p_list, it.begin, cur.has ? &cur.hold : nullptr, p_check, true)) {
				return false;
			}
			continue;
		}
		for (uint32_t i = it.begin; i < it.end; i++) {
			const PaintOp &op = c->ops[i];
			if (op.type == PAINT_PUSH_CLIP) {
				if (depth++ == 0) {
					outermost = cur;
				} else {
					levels.push_back(cur);
				}
				const int64_t k = e ? e->pushes.find(ordinal) : -1;
				ordinal++;
				if (k >= 0) {
					if (p_check && (op.force_mask || op.x().polygon_index >= 0)) {
						return false;
					}
					e->shapes[k] = op.shape;
					cur.hold = _hold_inside(cur.has ? &cur.hold : nullptr, op.shape);
					cur.has = true;
					seen++;
				} else {
					if (p_check && cur.has && (op.force_mask || op.x().polygon_index >= 0 || !_hold_admits(cur.hold, snap_box_rect(op.shape.rect)))) {
						return false;
					}
					cur.has = false;
				}
			} else if (op.type == PAINT_POP_CLIP) {
				if (depth > 1) {
					cur = levels[levels.size() - 1];
					levels.resize(levels.size() - 1);
					depth--;
				} else if (depth == 1) {
					cur = outermost;
					depth = 0;
				}
			} else if (p_check && cur.has) {
				active_tables = c->tables;
				Rect2 ink;
				if (!_clip_ink(op, ink, _by_glyphs(p_box) ? &cur.hold.rect : nullptr) || !_hold_admits(cur.hold, ink)) {
					if (op.type == PAINT_TEXT && glyph_clip_misses.size() < MAX_GLYPH_CLIP_MISSES) {
						glyph_clip_misses.insert(p_box);
					}
					return false;
				}
			}
		}
	}
	return !p_check || !e || seen == e->pushes.size();
}

// True when a clip of the box's chunk that was left out has another shape now.
bool CanvasPainter::_left_out_clip_changed(const DisplayList &p_list, BoxId p_box) const {
	ElidedChunk *const *found = elided_chunks.getptr(p_box);
	const DisplayChunk *c = p_box < p_list.chunks.size() ? p_list.chunks[p_box] : nullptr;
	if (!found || !c) {
		return false;
	}
	uint32_t ordinal = 0;
	for (const PaintOp &op : c->ops) {
		if (op.type == PAINT_PUSH_CLIP) {
			const int64_t k = (*found)->pushes.find(ordinal++);
			if (k >= 0 && memcmp(&(*found)->shapes[k], &op.shape, sizeof(RoundedRect)) != 0) {
				return true;
			}
		}
	}
	return false;
}

// The fast path draws the changed chunks without looking at the clips around them again. False when a clip that was left out would now
// have to cut something (content grown past it, its box shrunk over it, an outline or a layer inside): the page is recorded again.
// A clip that changed its shape (a bar's fill, a box that moved) is checked against all that is inside it, and stays left out when
// that still fits: the outermost such clip around a changed chunk is looked at once, for everything below it.
bool CanvasPainter::_idle_clips_still_hold(const DisplayList &p_list) {
	if (elided_chunks.is_empty()) {
		return true;
	}
	HashSet<BoxId> moved; // chunks with a left out clip of another shape
	for (BoxId cid : p_list.changed_chunks) {
		if (_left_out_clip_changed(p_list, cid)) {
			moved.insert(cid);
		}
	}
	HashSet<BoxId> looked; // deep looks made
	const ChunkTables *saved_tables = active_tables;
	bool ok = true;
	for (uint32_t i = 0; i < p_list.changed_chunks.size() && ok; i++) {
		const BoxId cid = p_list.changed_chunks[i];
		BoxId top = INVALID_BOX;
		if (!moved.is_empty()) {
			for (BoxId b = cid; b != INVALID_BOX && b < p_list.chunks.size() && p_list.chunks[b]; b = p_list.chunks[b]->parent_chunk) {
				if (moved.has(b)) {
					top = b;
				}
				if (b == 0) {
					break;
				}
			}
		}
		const BoxId box = top == INVALID_BOX ? cid : top;
		if (top != INVALID_BOX) {
			if (looked.has(top)) {
				continue;
			}
			looked.insert(top);
		}
		const ClipHold *hold = clip_holds.getptr(box);
		if (!hold && !elided_chunks.has(box)) {
			continue;
		}
		const ClipHold around = hold ? *hold : ClipHold(); // (the map may move under the pointer)
		ok = _check_clips(p_list, box, hold ? &around : nullptr, true, top != INVALID_BOX);
	}
	active_tables = saved_tables;
	return ok;
}

// True unless the environment variable is set to 0: the A/B switches of the painter's speed-ups (GODOT_HTML_UI_ORDER, GODOT_HTML_UI_SHADOW_RING,
// GODOT_HTML_UI_COPY_RECT).
bool CanvasPainter::_env_on(const char *p_name) {
	OS *os = OS::get_singleton();
	return !os || os->get_environment(p_name) != "0";
}

// What the engine batches a command of an op with: the key of the texture (and font, and shader variant) it is drawn from, and the box its
// ink stays inside. The engine starts a draw call at every change of texture inside an item (renderer_canvas_render_rd.cpp), so a run that
// goes data texture, font atlas, image, data texture... costs a draw call for each. False for an op that draws nothing. The ink of an op
// that cannot be bounded cheaply is r_bounded = false: nothing is moved across it.
bool CanvasPainter::_plan_key(const PaintOp &p_op, uint64_t &r_key, Rect2 &r_ink, bool &r_bounded) const {
	r_ink = Rect2();
	r_bounded = true;
	switch (p_op.type) {
		case PAINT_BOX:
		case PAINT_OUTLINE:
		case PAINT_FOCUS_RING:
			r_key = quad_key;
			r_ink = snap_box_rect(p_op.shape.rect).grow(1.0f); // the quad _draw_box() draws
			return true;
		case PAINT_GRADIENT:
			r_key = quad_key;
			r_ink = p_op.shape.rect.grow(1.5f);
			return true;
		case PAINT_SHADOW: {
			if (p_op.x().shadow.color.a <= 0.0f) {
				return false;
			}
			r_key = quad_key;
			if (p_op.x().shadow.inset) {
				r_ink = p_op.shape.rect.grow(1.5f);
			} else {
				// The quad is the casting box moved, grown by the spread and by three deviations of the blur (and a pixel).
				const float grow = p_op.x().shadow.spread + 1.5f * MAX(p_op.x().shadow.blur, 0.0f) + 1.5f;
				r_ink = Rect2(p_op.shape.rect.position + Vector2(p_op.x().shadow.offset_x, p_op.x().shadow.offset_y), p_op.shape.rect.size).grow(grow);
			}
			return true;
		}
		case PAINT_IMAGE:
			if (!p_op.texture.is_valid()) {
				return false;
			}
			r_key = hmix(0x14A6E000ULL, p_op.texture.get_id());
			r_ink = p_op.shape.rect.grow(0.5f);
			return true;
		case PAINT_STYLEBOX:
			r_key = hmix(0x57701E80ULL, (uint64_t)p_op.resource_index);
			r_bounded = false; // a stylebox draws its margins around the rectangle
			return true;
		case PAINT_TEXT: {
			if (p_op.box == INVALID_BOX || (uint32_t)p_op.box >= tree->boxes.size()) {
				return false;
			}
			const Box &box = tree->boxes[p_op.box];
			if (p_op.text_fragment < 0 || p_op.text_fragment >= box.text_fragments.size()) {
				return false;
			}
			const TextFragment &frag = box.text_fragments[p_op.text_fragment];
			if (!frag.shaped.is_valid()) {
				return false;
			}
			TextServer *ts = TS.ptr(); // (TS counts a reference each time)
			const Glyph *glyphs = ts->shaped_text_get_glyphs(frag.shaped);
			const int64_t count = ts->shaped_text_get_glyph_count(frag.shaped);
			if (count <= 0 || !glyphs) {
				return false;
			}
			r_key = text_texture_key(glyphs[0], p_op.text_msdf);
			const ComputedStyle *style = frag.style() ? frag.style() : box.style;
			if (p_op.x().stroke_width > 0.0f || p_op.x().fx_count != 0 || frag.flow != FRAME_H || !style) {
				r_bounded = false;
				return true;
			}
			// The line box, and what the glyphs reach above and below the baseline (a small line-height lets them out of it).
			const float ascent = (float)ts->shaped_text_get_ascent(frag.shaped);
			const float descent = (float)ts->shaped_text_get_descent(frag.shaped);
			const float side = 2.0f + 0.25f * style->font_size; // (an italic's overhang)
			Rect2 ink = frag.rect;
			ink = ink.merge(Rect2(frag.rect.position.x, frag.baseline - ascent, frag.rect.size.x, ascent + descent));
			ink = ink.grow_individual(side, 1.0f, side, 1.0f);
			const float shift = MAX(Math::abs(p_op.x().text_shift.x), Math::abs(p_op.x().text_shift.y));
			Rect2 all = ink.grow(shift);
			for (const Shadow &sh : style->inherited_text().text_shadow) {
				// (a shadow's blur is not drawn: it is the glyphs again, moved)
				all = all.merge(Rect2(ink.position + Vector2(sh.offset_x, sh.offset_y), ink.size).grow(shift));
			}
			r_ink = all;
			return true;
		}
		default:
			return false; // a slot, or an op with its own item
	}
}

// The order a run draws its ops in. A run is one canvas item whose commands the engine draws in order, and starts a draw call at every
// change of texture; a list of rows with a background, a text and an icon each alternates between the data texture, a font atlas and an
// image, a draw call for each. Ops whose ink does not overlap draw the same in any order, so they are grouped by texture: an op joins the
// latest batch with its texture, unless something that is drawn after that batch, and was painted before the op, overlaps it. An op
// that cannot be bounded stays behind everything painted before it. r_order is empty when that is the paint order.
void CanvasPainter::_plan_run(const Spec &p_spec, LocalVector<int32_t> &r_order, int &r_batches, int &r_batches_paint_order) const {
	struct Batch {
		uint64_t key = 0;
		Rect2 bounds; // the union of the ink in it
		bool has_ink = false;
		bool unbounded = false;
		LocalVector<Rect2> inks;
		LocalVector<int32_t> ops;
	};
	static const int PLAN_MAX_OPS = 1024;
	r_order.clear();
	r_batches = 0;
	r_batches_paint_order = 0;
	const int n = p_spec.op_end - p_spec.op_begin;
	if (n <= 0) {
		return;
	}
	LocalVector<Batch *> batches;
	uint64_t paint_key = 0;
	bool paint_has_key = false;
	const bool plan = order_by_texture && n <= PLAN_MAX_OPS && n >= 3;
	for (int i = p_spec.op_begin; i < p_spec.op_end; i++) {
		_select_tables(i);
		uint64_t key = 0;
		Rect2 ink;
		bool bounded = true;
		if (!_plan_key(_op_at(i), key, ink, bounded)) {
			if (plan) {
				if (batches.is_empty()) {
					batches.push_back(memnew(Batch));
				}
				batches[batches.size() - 1]->ops.push_back(i);
			}
			continue;
		}
		if (!paint_has_key || paint_key != key) {
			r_batches_paint_order++;
		}
		paint_key = key;
		paint_has_key = true;
		if (!plan) {
			continue;
		}
		const bool has_ink = ink.size.x > 0.0f && ink.size.y > 0.0f;
		int target = -1;
		for (int j = (int)batches.size() - 1; j >= 0; j--) {
			const Batch *b = batches[j];
			if (b->key == key) {
				target = j; // nothing drawn after it has been found in the way
				break;
			}
			// Going further back puts the op before this batch: only when nothing in it overlaps the op.
			bool conflict = b->unbounded || (!bounded && b->has_ink);
			if (!conflict && has_ink && b->has_ink && b->bounds.intersects(ink, false)) {
				for (const Rect2 &r : b->inks) {
					if (r.intersects(ink, false)) {
						conflict = true;
						break;
					}
				}
			}
			if (conflict) {
				break;
			}
		}
		if (target < 0) {
			Batch *b = memnew(Batch);
			b->key = key;
			batches.push_back(b);
			target = (int)batches.size() - 1;
		}
		Batch *b = batches[target];
		b->ops.push_back(i);
		if (!bounded) {
			b->unbounded = true;
		} else if (has_ink) {
			b->bounds = b->has_ink ? b->bounds.merge(ink) : ink;
			b->has_ink = true;
			b->inks.push_back(ink);
		}
	}
	if (plan) {
		bool moved = false;
		int at = p_spec.op_begin;
		uint64_t last_key = 0;
		bool has_last = false;
		for (Batch *b : batches) {
			for (int32_t op : b->ops) {
				r_order.push_back(op - p_spec.op_begin); // relative: the patch of a bucket numbers its ops from 0
				moved = moved || op != at;
				at++;
			}
			if (!b->ops.is_empty() && b->key != 0) {
				if (!has_last || last_key != b->key) {
					r_batches++;
				}
				last_key = b->key;
				has_last = true;
			}
			memdelete(b);
		}
		if (!moved) {
			r_order.clear();
			r_batches = r_batches_paint_order;
		}
	} else {
		r_batches = r_batches_paint_order;
	}
}

// A layer whose children land on the same device pixels as they would without it: a plain layer (no viewport, material, filter, mask or
// group picture, no fade) that moves them by a whole number of device pixels (a scroll position, or no move at all). A plain rectangle
// or an interior inside it keeps its whole-pixel edges.
bool CanvasPainter::_layer_keeps_pixels(const PaintOp &p_op) const {
	if (p_op.x().viewport_index >= 0 || p_op.resource_index >= 0 || p_op.x().filter_index >= 0 || p_op.x().mask_index >= 0 || p_op.group_opacity || p_op.x().opacity < 1.0f) {
		return false;
	}
	const Transform2D &t = p_op.x().transform;
	if (t.columns[0] != Vector2(1, 0) || t.columns[1] != Vector2(0, 1)) {
		return false;
	}
	const Vector2 d = t.columns[2] * render_scale;
	return Math::abs(d.x - Math::round(d.x)) <= 0.002f && Math::abs(d.y - Math::round(d.y)) <= 0.002f;
}

// An op the simple variant of the shader draws as the full one does: a box or outline whose borders are none or solid, and what draws
// no op row of its own (text, images, styleboxes). Shadows and gradients, and any box with a dashed, dotted, double or relief side, are
// the full shader's.
bool CanvasPainter::_simple_eligible(const PaintOp &p_op) const {
	switch (p_op.type) {
		case PAINT_BOX:
		case PAINT_OUTLINE:
		case PAINT_FOCUS_RING:
			for (int i = 0; i < 4; i++) {
				if (p_op.border_widths[i] > 0.0f && p_op.border_styles[i] > BORDER_SOLID) {
					return false;
				}
			}
			return true;
		case PAINT_IMAGE:
		case PAINT_STYLEBOX:
		case PAINT_TEXT:
			return true;
		default:
			return false;
	}
}

void CanvasPainter::_record_fill_run(Node *p_node, const Spec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	p_node->row_start = 0;
	p_node->row_count = 0;
	cur_digest = 0xC0FFEEULL;
	if (p_spec.interiors) {
		stats.interior_runs++;
		for (int i = p_spec.op_begin; i < p_spec.op_end; i++) {
			Rect2 inner;
			const PaintOp &op = _op_at(i);
			if (!hoisted[i] || !_box_interior(op, inner)) {
				continue;
			}
			const Color &color = op.color;
			rs->canvas_item_add_rect(p_node->item, inner, color);
			if (record_digest) {
				cur_digest = hbytes(hbytes(cur_digest, &inner, sizeof(Rect2)), &color, sizeof(Color));
			}
		}
		if (record_digest) {
			p_node->rows_digest = 0;
			p_node->digest = hmix(cur_digest, 0);
		}
		return;
	}
	stats.fill_runs++;
	for (int i = p_spec.op_begin; i < p_spec.op_end; i++) {
		const PaintOp &op = _op_at(i);
		if (track_repaints) {
			stats.repainted.push_back(op.shape.rect);
			stats.repainted_ops.push_back(i);
		}
		const Rect2 r = snap_box_rect(op.shape.rect);
		if (r.size.x > 0.0f && r.size.y > 0.0f) {
			rs->canvas_item_add_rect(p_node->item, r, op.color);
		}
		if (record_digest) {
			cur_digest = hbytes(hbytes(cur_digest, &r, sizeof(Rect2)), &op.color, sizeof(Color));
		}
	}
	if (record_digest) {
		p_node->rows_digest = 0;
		p_node->digest = hmix(cur_digest, 0);
	}
}

void CanvasPainter::_record_run(Node *p_node, const Spec &p_spec) {
	const int rows = _run_rows(p_spec.op_begin, p_spec.op_end);
	const int start = _alloc_range(rows);
	if (start < 0) {
		alloc_failed = true;
		return;
	}
	p_node->row_start = start;
	p_node->row_count = rows;
	_begin_record(p_node->item, start, rows);
	_find_quad_texture(p_spec);
	int batches = 0;
	int batches_paint = 0;
	_plan_run(p_spec, p_node->run_order, batches, batches_paint);
	stats.run_batches += batches;
	stats.run_batches_paint_order += batches_paint;
	if (track_repaints) {
		for (int i = p_spec.op_begin; i < p_spec.op_end; i++) {
			_select_tables(i);
			if (_op_at(i).type == PAINT_PUSH_CLIP || _op_at(i).type == PAINT_POP_CLIP) {
				continue; // an empty pair inside a run
			}
			const Rect2 bounds = paint_op_bounds(*tree, _op_at(i));
			if (bounds.size.x > 0.0f && bounds.size.y > 0.0f) {
				stats.repainted.push_back(bounds);
				stats.repainted_ops.push_back(i);
			}
		}
	}
	const int op_total = p_spec.op_end - p_spec.op_begin;
	for (int k = 0; k < op_total; k++) {
		const int i = p_spec.op_begin + (p_node->run_order.is_empty() ? k : p_node->run_order[k]);
		_select_tables(i);
		const PaintOp &op = _op_at(i);
		switch (op.type) {
			case PAINT_BOX:
			case PAINT_OUTLINE:
			case PAINT_FOCUS_RING: {
				_draw_run_box(p_spec, i, op);
			} break;
			case PAINT_SHADOW:
				_draw_shadow(op);
				break;
			case PAINT_GRADIENT:
				_draw_gradient(op);
				break;
			case PAINT_IMAGE:
				_draw_image(op);
				break;
			case PAINT_STYLEBOX:
				_draw_stylebox(op);
				break;
			case PAINT_TEXT:
				_draw_text(op);
				break;
			default:
				break; // PAINT_SLOT: the view positions the Control; nothing is drawn.
		}
	}
	_end_record(p_node);
}

// The opacity of a layer that is a canvas group (a filter or a material): the group draws its picture with `self_modulate`, which its
// children do not inherit. What the layers around it pass down (a plain opacity layer is a modulate the items below it inherit) is
// taken back for the children, and goes onto the picture instead, so that it applies once.
void CanvasPainter::_set_group_opacity(RID p_item, const PaintOp &p_op) {
	RenderingServer *rs = RenderingServer::get_singleton();
	const float inherited = MAX(p_op.x().ancestor_alpha, 0.001f);
	rs->canvas_item_set_modulate(p_item, Color(1, 1, 1, 1.0f / inherited));
	rs->canvas_item_set_self_modulate(p_item, Color(1, 1, 1, p_op.x().opacity * inherited));
}

void CanvasPainter::_record_group(Node *p_node, const Spec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	_select_tables(p_spec.op_begin);
	const PaintOp &op = _op_at(p_spec.op_begin);
	if (p_spec.kind == Node::VIEWPORT) {
		_record_viewport(p_node, p_spec);
		return;
	}
	if (p_spec.kind == Node::CLIP) {
		if (_clip_is_scissor(op, p_spec.square)) {
			if (p_spec.square) {
				stats.square_clips++;
			}
			// A scissor: the item has no commands of its own, so its clip rectangle is given explicitly.
			rs->canvas_item_set_clip(p_node->item, true);
			_apply_clip(p_node, op);
			return;
		}
		if (const int kind = _wants_ambient(p_node->parent, p_spec)) {
			// Nothing but runs inside: no group. The item draws nothing; its runs' shader clips them (PNT-4).
			_setup_ambient(p_node, p_spec, kind);
			return;
		}
		// A rounded clip: the item draws the shape itself and, as a clip-only canvas group, masks its children with it.
		p_node->is_group = true;
		if (!mask_material.is_valid()) {
			mask_material = rs->material_create();
			rs->material_set_shader(mask_material, get_shared_mask_shader());
			rs->material_set_param(mask_material, "ops", ops_texture);
		}
		rs->canvas_item_set_material(p_node->item, mask_material);
		RSE::CanvasGroupMode clip_mode = RSE::CANVAS_GROUP_MODE_CLIP_ONLY;
#ifdef HTML_UI_GDEXTENSION
		// Stock Godot's copy of the target for a clip-only group has alpha 1 everywhere, so inside one of our transparent viewports the
		// clip would turn black where nothing is drawn. A transparent group clips the children's own picture instead.
		for (const Node *n = p_node; n; n = n->parent) {
			if (n->viewport.is_valid()) {
				clip_mode = RSE::CANVAS_GROUP_MODE_TRANSPARENT;
				break;
			}
		}
#endif
		rs->canvas_item_set_canvas_group_mode(p_node->item, clip_mode, 5.0f, false, 0.0f, false);
		const int count = _clip_rows(op);
		const int start = _alloc_range(count);
		if (start < 0) {
			alloc_failed = true;
			return;
		}
		p_node->row_start = start;
		p_node->row_count = count;
		_begin_record(p_node->item, start, count);
		if (op.x().polygon_index >= 0) {
			_draw_polygon(op);
		} else {
			PaintOp mask;
			mask.shape = op.shape;
			mask.color = Color(1, 1, 1, 1);
			_draw_box(mask, false);
		}
		_end_record(p_node);
		return;
	}
	if (track_repaints) {
		stats.repainted.push_back(op.shape.rect);
		stats.repainted_ops.push_back(p_spec.op_begin);
	}
	if (op.x().mask_index >= 0 && op.x().mask_index < _masks().size()) {
		// mask-image: a transparent canvas group whose own draw, a quad over what the mask lets through, runs the mask shader over the picture.
		p_node->is_group = true;
		rs->canvas_item_set_transform(p_node->item, op.x().transform);
		p_node->material = rs->material_create();
		rs->material_set_shader(p_node->material, get_mask_layer_shader());
		rs->material_set_param(p_node->material, "ops", ops_texture);
		rs->canvas_item_set_material(p_node->item, p_node->material);
		rs->canvas_item_set_canvas_group_mode(p_node->item, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 5.0f, false, 0.0f, false);
		_set_group_opacity(p_node->item, op);
		const MaskSpec &mask = _masks()[op.x().mask_index];
		const int count = _mask_rows(mask);
		const int start = _alloc_range(count);
		if (start < 0) {
			alloc_failed = true;
			return;
		}
		p_node->row_start = start;
		p_node->row_count = count;
		_write_mask(p_node, mask);
		_end_record(p_node);
		if (record_digest) {
			p_node->digest = _mask_digest(op, mask);
		}
		return;
	}
	if (op.x().filter_index >= 0 && op.x().filter_index < _filters().size()) {
		if (const int kind = _wants_ambient(p_node->parent, p_spec)) {
			// A filter of colour functions that the runs below it can apply themselves, with nothing else inside: a plain layer (PNT-16).
			_apply_layer(p_node, op);
			_setup_ambient(p_node, p_spec, kind);
			p_node->material_hash = _filters()[op.x().filter_index].hash;
			return;
		}
		p_node->is_group = true;
		rs->canvas_item_set_transform(p_node->item, op.x().transform);
		// filter: a canvas group whose own draw runs the filter shader over the picture of the element and what is inside it. The
		// group's region is the layer's rect plus what the blur reaches past it, so the mip levels the taps read are made.
		const FilterSpec &fs = _filters()[op.x().filter_index];
		float total2 = fs.sigma * fs.sigma;
		for (int s = 0; s < fs.shadow_count; s++) {
			total2 += fs.shadow_params[s][2] * fs.shadow_params[s][2];
		}
		const float reach = MIN(6.0f * Math::sqrt(total2), 400.0f);
		rs->canvas_item_set_canvas_group_mode(p_node->item, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 5.0f + reach, false, 0.0f, fs.mipmaps);
		_set_group_opacity(p_node->item, op);
		_apply_filter(p_node, fs);
		if (record_digest) {
			p_node->digest = hbytes(hfloat(hbytes(0x1A4E3ULL, &op.x().transform, sizeof(Transform2D)), op.x().opacity), &fs.hash, sizeof(uint64_t));
		}
		return;
	}
	if (op.resource_index >= 0 && op.resource_index < _materials().size() && _materials()[op.resource_index].material.is_valid() && _materials()[op.resource_index].material->get_shader().is_valid()) {
		rs->canvas_item_set_transform(p_node->item, op.x().transform);
		p_node->is_group = true;
		// -godot-material: a canvas group whose own draw (a rect over the box and the margin round it) runs the user's shader, which
		// reads the group's picture as screen_texture. Opacity rides on the group's modulate.
		const MaterialSpec &spec = _materials()[op.resource_index];
		p_node->material = rs->material_create();
		rs->material_set_shader(p_node->material, spec.material->get_shader()->get_rid());
		_apply_material(p_node, spec);
		rs->canvas_item_set_material(p_node->item, p_node->material);
		rs->canvas_item_set_canvas_group_mode(p_node->item, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 5.0f, false, 0.0f, false);
		_set_group_opacity(p_node->item, op);
		rs->canvas_item_add_rect(p_node->item, op.shape.rect, Color(1, 1, 1, 1));
		if (record_digest) {
			p_node->digest = hbytes(hfloat(hbytes(0x1A4E2ULL, &op.x().transform, sizeof(Transform2D)), op.x().opacity), &op.shape.rect, sizeof(Rect2));
		}
		return;
	}
	_apply_layer(p_node, op);
}

bool CanvasPainter::_clip_is_scissor(const PaintOp &p_op, bool p_square) const {
	return (!p_op.shape.is_rounded() || p_square) && !p_op.force_mask && p_op.x().polygon_index < 0;
}

// A scissor clip's rectangle changed (and nothing else about it): give the item the new one.
void CanvasPainter::_apply_clip(Node *p_node, const PaintOp &p_op) {
	RenderingServer::get_singleton()->canvas_item_set_custom_rect(p_node->item, true, p_op.shape.rect);
	if (record_digest) {
		p_node->digest = hbytes(0x5C155ULL, &p_op.shape.rect, sizeof(Rect2));
	}
	if (track_repaints) {
		stats.repainted.push_back(p_op.shape.rect);
		stats.repainted_ops.push_back((int)(&p_op - list->ops.ptr()));
	}
}

uint64_t CanvasPainter::_layer_params(const PaintOp &p_op) const {
	if (p_op.x().mask_index >= 0 && list && p_op.x().mask_index < _masks().size()) {
		return hfloat(hbytes(0x3A5CULL, &p_op.x().transform, sizeof(Transform2D)), p_op.x().opacity);
	}
	if (p_op.resource_index >= 0 && list && p_op.resource_index < _materials().size()) {
		return 0; // A -godot-material layer is keyed on all of it.
	}
	if (p_op.x().filter_index >= 0 || p_op.x().viewport_index >= 0) {
		return 0; // So is a filter layer (its filter's params aside) and a viewport layer, which has params of its own.
	}
	const uint64_t h = hfloat(hbytes(0x1A4E2ULL, &p_op.x().transform, sizeof(Transform2D)), p_op.x().opacity);
	return p_op.group_opacity ? hfloat(h, p_op.x().ancestor_alpha) : h;
}

// Sets a layer item's transform and group opacity (whether it is a group at all is part of its key).
void CanvasPainter::_apply_layer(Node *p_node, const PaintOp &p_op) {
	RenderingServer *rs = RenderingServer::get_singleton();
	p_node->is_group = p_op.group_opacity;
	if (p_op.x().mask_index >= 0 && list && p_op.x().mask_index < _masks().size()) {
		p_node->is_group = true;
		rs->canvas_item_set_transform(p_node->item, p_op.x().transform);
		p_node->layer_xform_sent = false; // not tracked on this branch: the next plain call sends its own
		p_node->layer_mode = 0;
		_set_group_opacity(p_node->item, p_op);
		p_node->params = _layer_params(p_op);
		if (record_digest) {
			p_node->digest = _mask_digest(p_op, _masks()[p_op.x().mask_index]);
		}
		return;
	}
	// Each call below is sent when what it sets is not what the item has (task 724, PNT-21): a fade changes one number a frame, a slide one matrix.
	if (!p_node->layer_xform_sent || p_node->layer_xform != p_op.x().transform || test_resend_layers) {
		rs->canvas_item_set_transform(p_node->item, p_op.x().transform);
		stats.layer_item_calls++;
		p_node->layer_xform = p_op.x().transform;
		p_node->layer_xform_sent = true;
		ambient_dirty = ambient_dirty || !ambients.is_empty(); // a clip below it (or beside it, in the page) is placed by the layers above
	}
	if (p_op.x().opacity < 1.0f && p_op.group_opacity) {
		// A real group: the subtree is drawn into the group's picture, which fades as one (items that overlap composite before they fade).
		// (An item with nothing to draw is a group only when it fits its children, which also makes the engine draw the picture.)
		if (p_node->layer_mode != 1 || test_resend_layers) {
			rs->canvas_item_set_canvas_group_mode(p_node->item, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 5.0f, true, 0.0f, false);
			p_node->layer_mode = 1;
			stats.layer_item_calls++;
		}
		_set_group_opacity(p_node->item, p_op);
	} else if (p_op.x().opacity < 1.0f) {
		// A modulate its items inherit: each fades by itself, right when nothing overlaps.
		if (p_node->layer_mode != 2 || test_resend_layers) {
			rs->canvas_item_set_canvas_group_mode(p_node->item, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 5.0f, false, 0.0f, false);
			p_node->layer_mode = 2;
			p_node->layer_alpha = -1.0f;
			stats.layer_item_calls++;
		}
		if (p_node->layer_alpha != p_op.x().opacity || test_resend_layers) {
			rs->canvas_item_set_modulate(p_node->item, Color(1, 1, 1, p_op.x().opacity));
			p_node->layer_alpha = p_op.x().opacity;
			stats.layer_item_calls++;
		}
	}
	p_node->params = _layer_params(p_op);
	if (record_digest) {
		p_node->digest = p_node->params;
	}
}

// backdrop-filter. The engine copies the back buffer for an item that asks (`copy_to_backbuffer`) before drawing it, and a second item
// whose material reads the screen texture then sees that copy, so: the node's own item asks for the copy and has nothing to draw,
// its child draws the filter shader's output over the border box. Two items, so that the copy is made before the child's mip
// levels are (the engine builds those when the draw that needs them comes up, and only copies on the item that asks).
void CanvasPainter::_record_backdrop(Node *p_node, const Spec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	_select_tables(p_spec.op_begin);
	const PaintOp &op = _op_at(p_spec.op_begin);
	if (op.x().filter_index < 0 || op.x().filter_index >= _filters().size()) {
		return;
	}
	const FilterSpec &fs = _filters()[op.x().filter_index];
	_set_copy_rect(p_node, Rect2(), 0.0f);
	p_node->extra_item = _new_item(p_node->item);
	stats.created++;
	p_node->material = rs->material_create();
	rs->material_set_shader(p_node->material, get_filter_shader(true));
	rs->canvas_item_set_material(p_node->extra_item, p_node->material);
	_apply_filter(p_node, fs);
	if (record_digest) {
		p_node->digest = hbytes(0xBAC4D50ULL, &fs.hash, sizeof(uint64_t));
	}
}

// The part of the render target the item of p_node asks the engine to copy before it is drawn (for a backdrop-filter or a blend layer to
// read what is behind it): its element's rectangle, grown by p_reach, in the item's own space (the engine takes it to the target). An
// empty rectangle, or the A/B switch off, asks for the whole target.
void CanvasPainter::_set_copy_rect(Node *p_node, const Rect2 &p_rect, float p_reach) {
	const bool full = !copy_rects || p_rect.size.x <= 0.0f || p_rect.size.y <= 0.0f;
#ifdef HTML_UI_GDEXTENSION
	p_node->reads_backdrop = true;
	p_node->reads_mipmaps = p_node->kind == Node::BACKDROP || p_reach > 2.0f;
	has_backdrop_readers = true;
#endif
	p_node->copy_full = full;
	p_node->copy_rect = full ? Rect2() : p_rect.grow(p_reach);
#ifdef HTML_UI_GDEXTENSION
	if (p_node->capture.is_valid()) {
		return; // it reads its capture, not a copy of the target
	}
#endif
	RenderingServer::get_singleton()->canvas_item_set_copy_to_backbuffer(p_node->item, true, p_node->copy_rect);
}

void CanvasPainter::get_backdrop_copies(int &r_full, float &r_area) const {
	r_full = 0;
	r_area = 0.0f;
	LocalVector<const Node *> todo;
	if (root) {
		todo.push_back(root);
	}
	while (!todo.is_empty()) {
		const Node *n = todo[todo.size() - 1];
		todo.remove_at(todo.size() - 1);
		if (n->copy_full) {
			r_full++;
		} else if (n->copy_rect.size.x > 0.0f) {
			r_area += n->copy_rect.get_area();
		}
		for (const Node *c : n->children) {
			todo.push_back(c);
		}
		for (const Node *c : n->chain) {
			todo.push_back(c);
		}
	}
}

// A shader() image: a leaf item with the user's shader as its material, drawing one rect (UV 0..1 across it). Its uniforms change in
// place (material_set_param) when only they differ from the last replay.
void CanvasPainter::_record_shader(Node *p_node, const Spec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	_select_tables(p_spec.op_begin);
	const PaintOp &op = _op_at(p_spec.op_begin);
	if (op.resource_index < 0 || op.resource_index >= _materials().size()) {
		return;
	}
	const MaterialSpec &spec = _materials()[op.resource_index];
	if (spec.material.is_null() || spec.material->get_shader().is_null()) {
		return;
	}
	if (track_repaints) {
		stats.repainted.push_back(op.shape.rect);
		stats.repainted_ops.push_back(p_spec.op_begin);
	}
	p_node->material = rs->material_create();
	rs->material_set_shader(p_node->material, spec.material->get_shader()->get_rid());
	_apply_material(p_node, spec);
	rs->canvas_item_set_material(p_node->item, p_node->material);
	rs->canvas_item_add_rect(p_node->item, op.shape.rect, Color(1, 1, 1, 1));
	if (record_digest) {
		p_node->digest = hbytes(0x5AADE2ULL, &op.shape.rect, sizeof(Rect2));
	}
}

uint64_t CanvasPainter::_viewport_hash(const ViewportSpec &p_spec) const {
	return hfloat(hmix(p_spec.hash, 0x71E3), render_scale);
}

// mix-blend-mode, isolation. The layer's items are drawn into a viewport of their own (the children of the node attach to its
// canvas, under an anchor item that maps the page's coordinates onto the viewport), and the node's own two items composite its
// picture: the first asks the engine for a copy of the render target behind it, the second draws the picture over its rect with
// the blend shader, which reads that copy as the backdrop.
void CanvasPainter::_record_viewport(Node *p_node, const Spec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	_select_tables(p_spec.op_begin);
	const PaintOp &op = _op_at(p_spec.op_begin);
	if (op.x().viewport_index < 0 || op.x().viewport_index >= _viewports().size()) {
		return;
	}
	if (track_repaints) {
		const ViewportSpec &tracked = _viewports()[op.x().viewport_index];
		stats.repainted.push_back(tracked.rect);
		stats.repainted_ops.push_back(p_spec.op_begin);
	}
	if (_viewports()[op.x().viewport_index].share_user) {
		_record_shared_plane(p_node, _viewports()[op.x().viewport_index]);
		return;
	}
	p_node->viewport = rs->viewport_create();
	p_node->canvas = rs->canvas_create();
	rs->viewport_attach_canvas(p_node->viewport, p_node->canvas);
	rs->viewport_set_transparent_background(p_node->viewport, true);
	// A blend or a backdrop filter inside reads the copy of what the viewport has drawn so far: its alpha says where nothing is yet.
	rs->viewport_set_keep_back_buffer_alpha(p_node->viewport, true);
	// Only while its picture is drawn by a visible item: a hidden page costs no render.
	rs->viewport_set_update_mode(p_node->viewport, RSE::VIEWPORT_UPDATE_WHEN_VISIBLE);
	rs->viewport_set_clear_mode(p_node->viewport, RSE::VIEWPORT_CLEAR_ALWAYS);
	rs->viewport_set_disable_3d(p_node->viewport, true);
	rs->viewport_set_active(p_node->viewport, true);
	if (_viewport_parent().is_valid()) {
		rs->viewport_set_parent_viewport(p_node->viewport, _viewport_parent());
	}
	p_node->anchor = _new_item(p_node->canvas);
	stats.created++;
	const ViewportSpec &spec = _viewports()[op.x().viewport_index];
	if (spec.projected) {
		// A projected plane needs nothing of the target behind it: its quad is drawn like any item, by the projection shader.
		if (spec.blend != 0) {
			_set_copy_rect(p_node, Rect2(), 0.0f);
		}
		p_node->extra_item = _new_item(p_node->item);
		stats.created++;
		p_node->material = rs->material_create();
		rs->material_set_shader(p_node->material, get_projection_shader(spec.blend != 0));
		rs->canvas_item_set_material(p_node->extra_item, p_node->material);
		rs->material_set_param(p_node->material, "picture", rs->viewport_get_texture(p_node->viewport));
		_apply_viewport(p_node, spec);
		if (record_digest) {
			p_node->digest = hbytes(0x71E3D1ULL, &spec.hash, sizeof(uint64_t));
		}
		return;
	}
	if (!spec.stages.is_empty()) {
		_record_stages(p_node, spec);
		if (record_digest) {
			p_node->digest = hbytes(0x71E3D6ULL, &spec.hash, sizeof(uint64_t));
		}
		return;
	}
	if (spec.filter >= 0 && spec.filter < _filters().size()) {
		// The filter's own canvas group, whose only content is the viewport's picture (the item `extra_item`), so what the picture holds
		// is no canvas group nested in it.
		const FilterSpec &fs = _filters()[spec.filter];
		p_node->material = rs->material_create();
		rs->material_set_shader(p_node->material, get_filter_shader(false));
		rs->canvas_item_set_material(p_node->item, p_node->material);
		float total2 = fs.sigma * fs.sigma;
		for (int s = 0; s < fs.shadow_count; s++) {
			total2 += fs.shadow_params[s][2] * fs.shadow_params[s][2];
		}
		rs->canvas_item_set_canvas_group_mode(p_node->item, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 5.0f + MIN(6.0f * Math::sqrt(total2), 400.0f), false, 0.0f, fs.mipmaps);
		p_node->extra_item = _new_item(p_node->item);
		stats.created++;
		p_node->extra_material = rs->material_create();
		rs->material_set_shader(p_node->extra_material, get_picture_shader());
		rs->canvas_item_set_material(p_node->extra_item, p_node->extra_material);
		rs->material_set_param(p_node->extra_material, "picture", rs->viewport_get_texture(p_node->viewport));
		_apply_viewport(p_node, spec);
		if (record_digest) {
			p_node->digest = hbytes(0x71E3D2ULL, &spec.hash, sizeof(uint64_t));
		}
		return;
	}
	if (spec.blend == 0) {
		// Normal blending: the picture is drawn over what is there like any item (premultiplied, faded by the item's alpha), with no
		// copy of the render target and no blend shader.
		p_node->extra_item = _new_item(p_node->item);
		stats.created++;
		p_node->extra_material = rs->material_create();
		rs->material_set_shader(p_node->extra_material, get_picture_shader());
		rs->canvas_item_set_material(p_node->extra_item, p_node->extra_material);
		rs->material_set_param(p_node->extra_material, "picture", rs->viewport_get_texture(p_node->viewport));
		_apply_viewport(p_node, spec);
		if (record_digest) {
			p_node->digest = hbytes(0x71E3D4ULL, &spec.hash, sizeof(uint64_t));
		}
		return;
	}
	_set_copy_rect(p_node, Rect2(), 0.0f);
	p_node->extra_item = _new_item(p_node->item);
	stats.created++;
	p_node->material = rs->material_create();
	rs->material_set_shader(p_node->material, get_blend_shader());
	rs->canvas_item_set_material(p_node->extra_item, p_node->material);
	rs->material_set_param(p_node->material, "picture", rs->viewport_get_texture(p_node->viewport));
	_apply_viewport(p_node, spec);
	if (record_digest) {
		p_node->digest = hbytes(0x71E3D0ULL, &_viewports()[op.x().viewport_index].hash, sizeof(uint64_t));
	}
}

// A filter list that mixes shaders and CSS functions. The page's picture of the element is drawn into the first viewport; each step
// is a canvas group (a shader's, or the filter shader's) whose only content is the picture of the one before; every step but the last
// is drawn into a viewport of its own, the last into the page. Nothing nests: every group holds one picture.
void CanvasPainter::_record_stages(Node *p_node, const ViewportSpec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	const int n = p_spec.stages.size();
	for (int k = 0; k < n; k++) {
		Node *g = p_node;
		if (k < n - 1) {
			g = memnew(Node);
			g->kind = Node::LAYER;
			g->viewport = rs->viewport_create();
			g->canvas = rs->canvas_create();
			rs->viewport_attach_canvas(g->viewport, g->canvas);
			rs->viewport_set_transparent_background(g->viewport, true);
			rs->viewport_set_update_mode(g->viewport, RSE::VIEWPORT_UPDATE_WHEN_VISIBLE);
			rs->viewport_set_clear_mode(g->viewport, RSE::VIEWPORT_CLEAR_ALWAYS);
			rs->viewport_set_disable_3d(g->viewport, true);
			rs->viewport_set_active(g->viewport, true);
			if (_viewport_parent().is_valid()) {
				rs->viewport_set_parent_viewport(g->viewport, _viewport_parent());
			}
			g->anchor = _new_item(g->canvas);
			g->item = _new_item(g->anchor);
			g->light_mask = light_mask;
			stats.created += 2;
			p_node->chain.push_back(g);
		}
		const ViewportStage &st = p_spec.stages[k];
		g->extra_item = _new_item(g->item);
		stats.created++;
		g->extra_material = rs->material_create();
		rs->material_set_shader(g->extra_material, get_picture_shader());
		rs->canvas_item_set_material(g->extra_item, g->extra_material);
		g->material = rs->material_create();
		if (st.filter >= 0 && st.filter < _filters().size()) {
			const FilterSpec &fs = _filters()[st.filter];
			rs->material_set_shader(g->material, get_filter_shader(false));
			float total2 = fs.sigma * fs.sigma;
			for (int s = 0; s < fs.shadow_count; s++) {
				total2 += fs.shadow_params[s][2] * fs.shadow_params[s][2];
			}
			rs->canvas_item_set_canvas_group_mode(g->item, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 5.0f + MIN(6.0f * Math::sqrt(total2), 400.0f), false, 0.0f, fs.mipmaps);
		} else if (st.material >= 0 && st.material < _materials().size() && _materials()[st.material].material.is_valid() && _materials()[st.material].material->get_shader().is_valid()) {
			rs->material_set_shader(g->material, _materials()[st.material].material->get_shader()->get_rid());
			rs->canvas_item_set_canvas_group_mode(g->item, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 5.0f, false, 0.0f, false);
		}
		rs->canvas_item_set_material(g->item, g->material);
	}
	_apply_stages(p_node, p_spec);
}

void CanvasPainter::_apply_stages(Node *p_node, const ViewportSpec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	const float scale = MAX(render_scale, 0.1f);
	const int n = p_spec.stages.size();
	// The element's own picture: the page's coordinates onto the viewport, as for any viewport layer.
	rs->viewport_set_size(p_node->viewport, MAX(1, (int)Math::ceil(p_spec.rect.size.x * scale)), MAX(1, (int)Math::ceil(p_spec.rect.size.y * scale)));
	rs->canvas_item_set_transform(p_node->anchor, Transform2D(Vector2(scale, 0), Vector2(0, scale), -p_spec.rect.position * scale));
	Rect2 input = p_spec.rect;
	RID texture = rs->viewport_get_texture(p_node->viewport);
	for (int k = 0; k < n; k++) {
		const ViewportStage &st = p_spec.stages[k];
		Node *g = k < n - 1 ? p_node->chain[k] : p_node;
		if (k < n - 1) {
			rs->viewport_set_size(g->viewport, MAX(1, (int)Math::ceil(st.rect.size.x * scale)), MAX(1, (int)Math::ceil(st.rect.size.y * scale)));
			rs->canvas_item_set_transform(g->anchor, Transform2D(Vector2(scale, 0), Vector2(0, scale), -st.rect.position * scale));
		}
		rs->material_set_param(g->extra_material, "picture", texture);
		rs->canvas_item_clear(g->extra_item);
		rs->canvas_item_add_rect(g->extra_item, input, Color(1, 1, 1, 1));
		if (st.filter >= 0 && st.filter < _filters().size()) {
			_apply_filter(g, _filters()[st.filter]);
		} else if (st.material >= 0 && st.material < _materials().size()) {
			_apply_material(g, _materials()[st.material]);
#ifdef HTML_UI_GDEXTENSION
			_set_mip_reader(g, false);
#endif
			rs->canvas_item_clear(g->item);
			rs->canvas_item_add_rect(g->item, st.rect, Color(1, 1, 1, 1));
		}
		if (k == n - 1) {
			// The last step fades its picture once: the plain layers around it are taken back for it (see _set_group_opacity).
			const float inherited = MAX(p_spec.inherited, 0.001f);
			rs->canvas_item_set_transform(g->item, p_spec.transform);
			rs->canvas_item_set_modulate(g->item, Color(1, 1, 1, 1.0f / inherited));
			rs->canvas_item_set_self_modulate(g->item, Color(1, 1, 1, p_spec.opacity));
		} else {
			texture = rs->viewport_get_texture(g->viewport);
		}
		input = st.rect;
	}
	p_node->material_hash = _viewport_hash(p_spec);
}

// A piece of a cut plane that has no content of its own: its quad is drawn by the projection shader from the picture of the piece that has
// the content (ViewportSpec::share_id), which is found by the id.
void CanvasPainter::_record_shared_plane(Node *p_node, const ViewportSpec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	p_node->shared_user = true;
	p_node->share_id = p_spec.share_id;
	share_users.push_back(p_node);
	if (p_spec.blend != 0) {
		_set_copy_rect(p_node, Rect2(), 0.0f);
	}
	p_node->extra_item = _new_item(p_node->item);
	stats.created++;
	p_node->material = rs->material_create();
	rs->material_set_shader(p_node->material, get_projection_shader(p_spec.blend != 0));
	rs->canvas_item_set_material(p_node->extra_item, p_node->material);
	_apply_viewport(p_node, p_spec);
	if (record_digest) {
		p_node->digest = hbytes(0x71E3D8ULL, &p_spec.hash, sizeof(uint64_t));
	}
}

void CanvasPainter::_link_shared(Node *p_node) {
	Node **owner = share_owners.getptr(p_node->share_id);
	if (!owner || !(*owner)->viewport.is_valid() || !p_node->material.is_valid()) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	const RID texture = rs->viewport_get_texture((*owner)->viewport);
	if (texture != p_node->applied_picture) {
		rs->material_set_param(p_node->material, "picture", texture);
		p_node->applied_picture = texture;
	}
}

// After a replay: the pieces that draw a picture find it again (its node may have been made new).
void CanvasPainter::_relink_shared() {
	for (Node *user : share_users) {
		_link_shared(user);
	}
}

// How often a layer's viewport is rendered: every frame its picture is seen (WHEN_VISIBLE), or once for each change of what is in it
// (ONCE: a new size, or a node below it that changed, which re-arms it in _reconcile() and _invalidate_ancestors_and_viewports()).
// With p_guard_nesting, a layer that sits in another one's picture, or holds one, stays on every frame: the engine does not say which of
// two nested viewports is rendered first, and a picture taken once from one that was not yet drawn would stay stale (task 720, PNT-7).
void CanvasPainter::_set_viewport_update(Node *p_node, bool p_static, int p_width, int p_height, bool p_guard_nesting) {
	RenderingServer *rs = RenderingServer::get_singleton();
	const bool once = p_static && !(p_guard_nesting && (p_node->in_viewport || p_node->nested_viewport));
	if (!once) {
		if (p_node->vp_static || p_node->vp_width == 0) {
			rs->viewport_set_update_mode(p_node->viewport, RSE::VIEWPORT_UPDATE_WHEN_VISIBLE);
		}
	} else if (!p_node->vp_static || p_node->vp_width != p_width || p_node->vp_height != p_height) {
		rs->viewport_set_update_mode(p_node->viewport, RSE::VIEWPORT_UPDATE_ONCE);
		stats.viewport_renders_armed++;
	}
	p_node->vp_static = once;
	p_node->vp_width = p_width;
	p_node->vp_height = p_height;
}

void CanvasPainter::_apply_viewport(Node *p_node, const ViewportSpec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!p_node->viewport.is_valid() && !p_node->shared_user) {
		return;
	}
	if (!p_spec.stages.is_empty()) {
		_apply_stages(p_node, p_spec);
		return;
	}
	if (p_spec.projected) {
		// The picture is drawn `resolution` times finer than the page; the polygon of the projected rect carries it to the screen.
		const float scale = MAX(render_scale, 0.1f) * MAX(p_spec.resolution, 1.0f);
		const int width = MAX(1, (int)Math::ceil(p_spec.rect.size.x * scale));
		const int height = MAX(1, (int)Math::ceil(p_spec.rect.size.y * scale));
		if (!p_node->shared_user) {
			rs->viewport_set_size(p_node->viewport, width, height);
			// A static plane's picture is rendered when it is new or has a new size (an empty texture); the changes of what is in it are
			// caught where the node is matched. Any other plane's picture is rendered every frame it is seen.
			_set_viewport_update(p_node, p_spec.is_static, width, height, false);
			rs->canvas_item_set_transform(p_node->anchor, Transform2D(Vector2(scale, 0), Vector2(0, scale), -p_spec.rect.position * scale));
			if (p_spec.share_id != 0) {
				p_node->share_id = p_spec.share_id;
				share_owners[p_spec.share_id] = p_node; // the pieces drawn from this picture find it by the id
			}
		}
		rs->canvas_item_set_transform(p_node->item, Transform2D());
		rs->canvas_item_clear(p_node->extra_item);
		const ProjectedQuad quad = html_ui_project_quad(Matrix4::from_floats(p_spec.matrix), p_spec.rect, p_spec.piece.is_empty() ? nullptr : &p_spec.piece);
		if (quad.visible) {
			Vector<Color> colors;
			colors.resize(quad.points.size());
			colors.fill(Color(1, 1, 1, 1));
			rs->canvas_item_add_polygon(p_node->extra_item, quad.points, colors);
			rs->material_set_param(p_node->material, "inv0", Vector3((real_t)quad.inverse[0], (real_t)quad.inverse[1], (real_t)quad.inverse[2]));
			rs->material_set_param(p_node->material, "inv1", Vector3((real_t)quad.inverse[3], (real_t)quad.inverse[4], (real_t)quad.inverse[5]));
			rs->material_set_param(p_node->material, "inv2", Vector3((real_t)quad.inverse[6], (real_t)quad.inverse[7], (real_t)quad.inverse[8]));
			// What the texture covers in plane coordinates (it is a pixel or less larger than the rect, being whole pixels).
			rs->material_set_param(p_node->material, "tex_rect", Vector4(p_spec.rect.position.x, p_spec.rect.position.y, width / scale, height / scale));
		}
		if (p_spec.blend != 0) {
			rs->material_set_param(p_node->material, "blend_mode", (int)p_spec.blend);
		}
		rs->canvas_item_set_self_modulate(p_node->extra_item, Color(1, 1, 1, p_spec.opacity));
		p_node->material_hash = _viewport_hash(p_spec);
		if (p_node->shared_user) {
			_link_shared(p_node);
		}
		return;
	}
	const float scale = MAX(render_scale, 0.1f);
	const int vp_w = MAX(1, (int)Math::ceil(p_spec.rect.size.x * scale));
	const int vp_h = MAX(1, (int)Math::ceil(p_spec.rect.size.y * scale));
	rs->viewport_set_size(p_node->viewport, vp_w, vp_h);
	_set_viewport_update(p_node, p_spec.is_static && quiet_layers, vp_w, vp_h, true);
	// Page coordinates to viewport pixels: the rect's corner to the origin, then the scale.
	rs->canvas_item_set_transform(p_node->anchor, Transform2D(Vector2(scale, 0), Vector2(0, scale), -p_spec.rect.position * scale));
	rs->canvas_item_set_transform(p_node->item, p_spec.transform);
	rs->canvas_item_clear(p_node->extra_item);
	if (p_spec.filter < 0 && p_spec.blend == 0) {
		const float inherited = MAX(p_spec.inherited, 0.001f);
		rs->canvas_item_set_modulate(p_node->item, Color(1, 1, 1, 1.0f / inherited));
		rs->canvas_item_set_self_modulate(p_node->extra_item, Color(1, 1, 1, p_spec.opacity));
		rs->canvas_item_add_rect(p_node->extra_item, p_spec.rect, Color(1, 1, 1, 1));
		p_node->material_hash = _viewport_hash(p_spec);
		return;
	}
	if (p_spec.filter >= 0 && list && p_spec.filter < _filters().size()) {
		// The filter group fades its picture once: the plain layers around it are taken back for it (see _set_group_opacity).
		const float inherited = MAX(p_spec.inherited, 0.001f);
		rs->canvas_item_set_modulate(p_node->item, Color(1, 1, 1, 1.0f / inherited));
		rs->canvas_item_set_self_modulate(p_node->item, Color(1, 1, 1, p_spec.opacity));
		rs->canvas_item_add_rect(p_node->extra_item, p_spec.rect, Color(1, 1, 1, 1));
		_apply_filter(p_node, _filters()[p_spec.filter]);
		p_node->material_hash = _viewport_hash(p_spec);
		return;
	}
	rs->canvas_item_add_rect(p_node->extra_item, p_spec.rect, Color(1, 1, 1, 1));
	_set_copy_rect(p_node, p_spec.rect, 2.0f); // the blend reads the backdrop at the layer's own pixels
	rs->material_set_param(p_node->material, "blend_mode", (int)p_spec.blend);
	rs->material_set_param(p_node->material, "opacity", p_spec.opacity);
	p_node->material_hash = _viewport_hash(p_spec);
}

void CanvasPainter::set_environment(RID p_parent_viewport, float p_scale) {
	p_scale = Math::round(CLAMP(p_scale, 0.1f, 16.0f) * 100.0f) / 100.0f;
	if (parent_viewport != p_parent_viewport || render_scale != p_scale) {
		chunk_map_valid = false;
	}
	parent_viewport = p_parent_viewport;
	render_scale = p_scale;
	if (root && root->viewport.is_valid()) {
		_apply_page_viewport(); // the page's own picture is as fine as the screen
	}
}

CanvasPainter::Node *CanvasPainter::_create_node(Node *p_parent, int p_spec) {
	const Spec &spec = specs[p_spec];
	Node *node = memnew(Node);
	node->parent = p_parent;
	node->kind = spec.kind;
	node->key = spec.key;
	node->content = spec.content;
	node->kids = spec.kids;
	node->params = spec.params;
	node->loose = spec.loose;
	node->in_viewport = p_parent->in_viewport || p_parent->kind == Node::VIEWPORT;
	if (spec.kind == Node::VIEWPORT && node->in_viewport) {
		// A layer below a layer: the one above it renders every frame from now on (see _set_viewport_update()).
		for (Node *a = p_parent; a; a = a->parent) {
			if (a->kind == Node::VIEWPORT && !a->nested_viewport) {
				a->nested_viewport = true;
				if (a->vp_static && a->viewport.is_valid()) {
					RenderingServer::get_singleton()->viewport_set_update_mode(a->viewport, RSE::VIEWPORT_UPDATE_WHEN_VISIBLE);
					a->vp_static = false;
				}
			}
		}
	}
	node->item = _new_item(p_parent->kind == Node::VIEWPORT ? p_parent->anchor : p_parent->item);
	node->light_mask = light_mask;
	stats.created++;
	if (spec.kind == Node::RUN) {
		_setup_run(node, spec);
	} else if (spec.kind == Node::BACKDROP) {
		_record_backdrop(node, spec);
	} else if (spec.kind == Node::SHADER) {
		_record_shader(node, spec);
	} else {
		_record_group(node, spec);
		_reconcile(node, p_spec);
	}
	return node;
}

// ---- Clips and colour filters drawn by their runs' shader (task 717, PNT-4 and PNT-16)

// A rounded clip is a canvas group in the engine (an offscreen pass, a mask draw and a copy for each clip, in every frame), and a filter of
// colour functions only (brightness, grayscale, saturate, contrast, invert on a hover or disabled state) is a canvas group too. When all that
// is inside one is runs (boxes, text, images: what the painter's shader draws) and plain layers, the group is not made: the runs go through
// the ambient variants of the shader, which put the clip's coverage on the colour (the maths of the group's mask draw, on the colour the run
// made) and take the colour through the filter's matrix. The node owns an Ambient, which holds the numbers the runs' materials are given.
//
// A pixel is taken to the clip's space in the vertex shader: the item's world transform (MODEL_MATRIX, which has every transform of the
// item's parents and the draw's own, a stretched text's) and then the inverse of the clip's world transform, which this class works out
// from the view's (set_world()) and the layers between (_refresh_ambients()). So a scroll layer inside the clip costs nothing: the world
// transform of what is drawn moves, the clip does not.

// The clip's colour filter folded into one matrix, when that gives the pixels the group would. The group applies each stage to the whole
// picture and clamps it; a colour matrix is affine and the over operator is a mix, so applying the matrix to each run first gives the same
// pixel as long as no stage clamps: the stages are tried on the corners of the colour cube (an affine map is extreme there) and a stage
// whose output leaves 0..1 means the group stays. Alpha must pass through (an opacity() stage fades a group as one, not each run).
bool CanvasPainter::_filter_folds(const FilterSpec &p_filter, float r_matrix[16]) const {
	if (p_filter.backdrop || p_filter.sigma > 0.0f || p_filter.shadow_count > 0 || p_filter.post_count != 0 || p_filter.pre_count <= 0 || p_filter.clip_rect[2] > 0.0f) {
		return false;
	}
	float m[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	float o[3] = { 0, 0, 0 };
	for (int st = 0; st < p_filter.pre_count && st < FilterSpec::MAX_STAGES; st++) {
		const float *s = p_filter.stages + st * 20;
		if (s[12] != 0.0f || s[13] != 0.0f || s[14] != 0.0f || s[15] != 1.0f || s[19] != 0.0f || s[3] != 0.0f || s[7] != 0.0f || s[11] != 0.0f) {
			return false;
		}
		float n[9];
		float no[3];
		for (int r = 0; r < 3; r++) {
			for (int c = 0; c < 3; c++) {
				n[r * 3 + c] = s[r * 4] * m[c] + s[r * 4 + 1] * m[3 + c] + s[r * 4 + 2] * m[6 + c];
			}
			no[r] = s[r * 4] * o[0] + s[r * 4 + 1] * o[1] + s[r * 4 + 2] * o[2] + s[16 + r];
		}
		for (int i = 0; i < 9; i++) {
			m[i] = n[i];
		}
		for (int i = 0; i < 3; i++) {
			o[i] = no[i];
		}
		for (int corner = 0; corner < 8; corner++) {
			const float x[3] = { (float)(corner & 1), (float)((corner >> 1) & 1), (float)((corner >> 2) & 1) };
			for (int r = 0; r < 3; r++) {
				const float y = m[r * 3] * x[0] + m[r * 3 + 1] * x[1] + m[r * 3 + 2] * x[2] + o[r];
				if (y < -0.0001f || y > 1.0001f) {
					return false;
				}
			}
		}
	}
	for (int r = 0; r < 3; r++) {
		r_matrix[r * 4] = m[r * 3];
		r_matrix[r * 4 + 1] = m[r * 3 + 1];
		r_matrix[r * 4 + 2] = m[r * 3 + 2];
		r_matrix[r * 4 + 3] = 0.0f;
	}
	r_matrix[12] = o[0];
	r_matrix[13] = o[1];
	r_matrix[14] = o[2];
	r_matrix[15] = 0.0f;
	return true;
}

// The digest of what an ambient holds (only with record_digest): a filter's matrix sent again in place changes it, as recording it again would.
static uint64_t ambient_digest(const float *p_shape, const float *p_matrix) {
	return hbytes(hbytes(0xA3B1E27ULL, p_shape, sizeof(float) * 12), p_matrix, sizeof(float) * 16);
}

// Nothing below p_spec but runs, plain layers and scissor clips: what a run's shader can draw in place of the group.
bool CanvasPainter::_subtree_is_runs(const Spec &p_spec) const {
	for (int s = p_spec.first_child; s >= 0; s = specs[s].next) {
		const Spec &c = specs[s];
		switch (c.kind) {
			case Node::RUN:
				break;
			case Node::CLIP: {
				_select_tables(c.op_begin);
				if (!_clip_is_scissor(_op_at(c.op_begin), c.square)) {
					return false;
				}
			} break;
			case Node::LAYER: {
				_select_tables(c.op_begin);
				const PaintOp &op = _op_at(c.op_begin);
				if (op.x().viewport_index >= 0 || op.x().filter_index >= 0 || op.x().mask_index >= 0 || op.resource_index >= 0 || op.group_opacity) {
					return false;
				}
			} break;
			default:
				return false;
		}
		if (!_subtree_is_runs(c)) {
			return false;
		}
	}
	return true;
}

// 0 for a group as before, else an Ambient::Kind + 1: this clip or filter layer is drawn by its runs' shader. Only outside every other
// canvas group (the world transform of what is drawn in a group is not the page's) and every other ambient (a run takes one set of numbers).
int CanvasPainter::_wants_ambient(const Node *p_parent, const Spec &p_spec) const {
	if (!list || (p_spec.kind != Node::CLIP && p_spec.kind != Node::LAYER)) {
		return 0;
	}
	_select_tables(p_spec.op_begin);
	const PaintOp &op = _op_at(p_spec.op_begin);
	int kind = 0;
	if (p_spec.kind == Node::CLIP) {
		if (!shader_clips || !world_valid || _clip_is_scissor(op, p_spec.square) || op.force_mask || op.x().polygon_index >= 0 || !op.shape.is_rounded()) {
			return 0;
		}
		// A clip-path masks the element's picture once, the element's own background and border included; a shader would clip each of them
		// (twice the coverage on the rim where they overlap). An overflow clip is a clip of each draw in Chrome too.
		if (op.box != INVALID_BOX && tree && (uint32_t)op.box < tree->boxes.size()) {
			const Box &box = tree->boxes[op.box];
			if (box.style && box.style->clip().clip_path.kind != ClipPath::NONE) {
				return 0;
			}
		}
		kind = Ambient::CLIP + 1;
	} else {
		if (!fold_filters || op.x().filter_index < 0 || op.x().filter_index >= _filters().size() || op.x().viewport_index >= 0 || op.x().mask_index >= 0 || op.resource_index >= 0 || op.group_opacity || op.x().opacity < 1.0f || op.x().ancestor_alpha < 1.0f) {
			return 0;
		}
		float matrix[16];
		if (!_filter_folds(_filters()[op.x().filter_index], matrix)) {
			return 0;
		}
		kind = Ambient::COLOR + 1;
	}
	for (const Node *n = p_parent; n; n = n->parent) {
		if (n->amb || n->is_group || n->kind == Node::VIEWPORT) {
			return 0;
		}
	}
	return _subtree_is_runs(p_spec) ? kind : 0;
}

CanvasPainter::Node *CanvasPainter::_ambient_of(Node *p_node) const {
	for (Node *n = p_node; n; n = n->parent) {
		if (n->amb) {
			return n;
		}
	}
	return nullptr;
}

void CanvasPainter::_setup_ambient(Node *p_node, const Spec &p_spec, int p_kind) {
	_select_tables(p_spec.op_begin);
	const PaintOp &op = _op_at(p_spec.op_begin);
	Ambient *amb = memnew(Ambient);
	amb->kind = (Ambient::Kind)(p_kind - 1);
	if (amb->kind == Ambient::CLIP) {
		const Vector2 hs = op.shape.rect.size * 0.5f;
		const Vector2 c = op.shape.rect.position + hs;
		const float shape[12] = { (float)c.x, (float)c.y, (float)hs.x, (float)hs.y, (float)op.shape.radii[0].x, (float)op.shape.radii[0].y, (float)op.shape.radii[1].x, (float)op.shape.radii[1].y, (float)op.shape.radii[2].x, (float)op.shape.radii[2].y, (float)op.shape.radii[3].x, (float)op.shape.radii[3].y };
		memcpy(amb->shape, shape, sizeof(shape));
		stats.shader_clips++;
	} else {
		_filter_folds(_filters()[op.x().filter_index], amb->matrix);
		stats.folded_filters++;
	}
	p_node->amb = amb;
	ambients.push_back(p_node);
	ambient_dirty = true;
	if (record_digest) {
		p_node->digest = ambient_digest(amb->shape, amb->matrix);
	}
}

void CanvasPainter::_release_ambient(Node *p_node) {
	RenderingServer *rs = RenderingServer::get_singleton();
	for (RID &m : p_node->amb->materials) {
		if (rs && m.is_valid()) {
			rs->free_rid(m);
		}
	}
	for (uint32_t i = 0; i < ambients.size(); i++) {
		if (ambients[i] == p_node) {
			ambients.remove_at_unordered(i);
			break;
		}
	}
	memdelete(p_node->amb);
	p_node->amb = nullptr;
}

// Gives a material the numbers an Ambient holds. (The colour matrix and the clip's shape are set once, the clip's transform when it moves.)
void CanvasPainter::_send_ambient(const Ambient &p_amb, RID p_material) const {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (p_amb.kind == Ambient::CLIP) {
		const float *s = p_amb.shape;
		rs->material_set_param(p_material, "clip_s", Vector4(s[0], s[1], s[2], s[3]));
		rs->material_set_param(p_material, "clip_r1", Vector4(s[4], s[5], s[6], s[7]));
		rs->material_set_param(p_material, "clip_r2", Vector4(s[8], s[9], s[10], s[11]));
		rs->material_set_param(p_material, "clip_on", 1.0f);
		rs->material_set_param(p_material, "clip_a", p_amb.to_clip.columns[0]);
		rs->material_set_param(p_material, "clip_b", p_amb.to_clip.columns[1]);
		rs->material_set_param(p_material, "clip_o", p_amb.to_clip.columns[2]);
	} else {
		const float *m = p_amb.matrix;
		rs->material_set_param(p_material, "cm_r0", Vector4(m[0], m[1], m[2], 0));
		rs->material_set_param(p_material, "cm_r1", Vector4(m[4], m[5], m[6], 0));
		rs->material_set_param(p_material, "cm_r2", Vector4(m[8], m[9], m[10], 0));
		rs->material_set_param(p_material, "cm_o", Vector4(m[12], m[13], m[14], 0));
		rs->material_set_param(p_material, "cm_on", 1.0f);
	}
}

RID CanvasPainter::_ambient_material(Node *p_provider, bool p_simple) {
	Ambient &amb = *p_provider->amb;
	RID &mat = amb.materials[p_simple ? 1 : 0];
	if (!mat.is_valid()) {
		RenderingServer *rs = RenderingServer::get_singleton();
		mat = rs->material_create();
		rs->material_set_shader(mat, get_ambient_shader(p_simple));
		if (ops_texture.is_valid()) {
			rs->material_set_param(mat, "ops", ops_texture);
		}
		_send_ambient(amb, mat);
	}
	return mat;
}

// A layer moved, or the view did: each clip's transform from the world to its own space is worked out again and the materials told when it
// is not what they hold. The world transform of a clip is the view's, then every layer between (a plain layer's item transform).
void CanvasPainter::_refresh_ambients() {
	ambient_dirty = false;
	RenderingServer *rs = RenderingServer::get_singleton();
	for (Node *node : ambients) {
		Ambient &amb = *node->amb;
		if (amb.kind != Ambient::CLIP) {
			continue;
		}
		Transform2D chain;
		for (const Node *n = node->parent; n; n = n->parent) {
			if (n->kind == Node::LAYER && n->layer_xform_sent) {
				chain = n->layer_xform * chain;
			}
		}
		const Transform2D at = world * chain;
		Transform2D inverse;
		const float det = at.determinant();
		if (Math::abs(det) < 1e-12f) {
			inverse = Transform2D(0, 0, 0, 0, 1.0e9f, 1.0e9f); // collapsed: nothing of it is inside the clip
		} else {
			inverse = at.affine_inverse();
		}
		if (amb.sent && amb.to_clip == inverse) {
			continue;
		}
		amb.to_clip = inverse;
		amb.sent = true;
		for (RID &m : amb.materials) {
			if (m.is_valid()) {
				rs->material_set_param(m, "clip_a", inverse.columns[0]);
				rs->material_set_param(m, "clip_b", inverse.columns[1]);
				rs->material_set_param(m, "clip_o", inverse.columns[2]);
			}
		}
	}
}

void CanvasPainter::set_world(const Transform2D &p_world, bool p_valid) {
	if (p_valid != world_valid) {
		world_valid = p_valid;
		world = p_world;
		if (root) {
			clear(); // what was drawn as groups or by shader was decided for the other
		}
		return;
	}
	if (world != p_world) {
		world = p_world;
		if (!ambients.is_empty()) {
			_refresh_ambients();
		}
	}
}

void CanvasPainter::count_groups(int &r_clip_groups, int &r_filter_groups, int &r_other_groups, int &r_viewports, int &r_shader_clips, int &r_folded_filters) const {
	r_clip_groups = r_filter_groups = r_other_groups = r_viewports = r_shader_clips = r_folded_filters = 0;
	LocalVector<const Node *> todo;
	if (root) {
		todo.push_back(root);
	}
	while (!todo.is_empty()) {
		const Node *n = todo[todo.size() - 1];
		todo.remove_at(todo.size() - 1);
		if (n->amb) {
			(n->amb->kind == Ambient::CLIP ? r_shader_clips : r_folded_filters)++;
		} else if (n->kind == Node::VIEWPORT) {
			r_viewports++;
		} else if (n->is_group) {
			if (n->kind == Node::CLIP) {
				r_clip_groups++;
			} else if (n->filter_key != 0 || n->material.is_valid()) {
				r_filter_groups++;
			} else {
				r_other_groups++;
			}
		}
		for (const Node *c : n->children) {
			todo.push_back(c);
		}
		for (const Node *c : n->chain) {
			todo.push_back(c);
		}
	}
}

void CanvasPainter::count_scissors(int &r_scissors, int &r_idle) const {
	r_scissors = 0;
	r_idle = root ? elided_clips : 0;
	LocalVector<const Node *> todo;
	if (root) {
		todo.push_back(root);
	}
	while (!todo.is_empty()) {
		const Node *n = todo[todo.size() - 1];
		todo.remove_at(todo.size() - 1);
		if (n->kind == Node::CLIP && !n->is_group && !n->amb) {
			r_scissors++;
		}
		for (const Node *c : n->children) {
			todo.push_back(c);
		}
		for (const Node *c : n->chain) {
			todo.push_back(c);
		}
	}
}

// Gives a run's item its material and filter and records the run into it (an item that is new, or one that was cleared).
void CanvasPainter::_setup_run(Node *p_node, const Spec &p_spec) {
	RenderingServer *rs = RenderingServer::get_singleton();
	RID want; // a run of plain rectangles takes the engine's own shader
	if (Node *provider = _ambient_of(p_node->parent)) {
		// Under a clip or a colour filter that is drawn by the runs' shader: the variant that has its numbers (a plain rectangle takes the simple one).
		want = _ambient_material(provider, p_spec.fill || p_spec.simple);
		if (!p_spec.fill && p_spec.simple) {
			stats.simple_runs++;
		}
	} else if (!p_spec.fill) {
		if (p_spec.simple) {
			if (!simple_material.is_valid()) {
				simple_material = rs->material_create();
				rs->material_set_shader(simple_material, get_simple_shader());
				rs->material_set_param(simple_material, "ops", ops_texture);
			}
			want = simple_material;
			stats.simple_runs++;
		} else {
			want = _full_material();
		}
	}
	if (p_node->run_material != want) {
		rs->canvas_item_set_material(p_node->item, want);
		p_node->run_material = want;
	}
	const bool nearest = p_spec.nearest && !p_spec.fill;
	if (p_node->nearest != nearest) {
		rs->canvas_item_set_default_texture_filter(p_node->item, nearest ? RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST : (RSE::CanvasItemTextureFilter)default_filter);
		p_node->nearest = nearest;
	}
	p_node->rows = p_spec.rows;
	if (p_spec.fill) {
		_record_fill_run(p_node, p_spec);
	} else {
		_record_run(p_node, p_spec);
	}
}

// A run whose commands changed takes the item of a node that would be freed (or of itself): the item is cleared and the run recorded into
// it again, which saves a pair of server calls and a free, and keeps the item's place among its siblings.
CanvasPainter::Node *CanvasPainter::_recycle_run(Node *p_node, const Spec &p_spec) {
	RenderingServer::get_singleton()->canvas_item_clear(p_node->item);
	if (p_node->row_count > 0) {
		_free_range(p_node->row_start, p_node->row_count);
	}
	p_node->row_start = 0;
	p_node->row_count = 0;
	p_node->key = p_spec.key;
	p_node->content = p_spec.content;
	p_node->digest = 0;
	p_node->rows_digest = 0;
	p_node->cmd_digest = 0;
	stats.created++;
	stats.recycled++;
	_setup_run(p_node, p_spec);
	return p_node;
}

// A run that matched on its commands and not on its rows: the quads are as they were, so the rows are written again in place and uploaded
// with the texture, and no canvas item is touched. False when the rows do not come out the same in number (then the caller records it again).
bool CanvasPainter::_rewrite_rows(Node *p_node, const Spec &p_spec) {
	const bool had_failed = alloc_failed;
	alloc_failed = false;
	rows_only = true;
	next_row = p_node->row_start;
	row_limit = p_node->row_start + p_node->row_count;
	const int op_total = p_spec.op_end - p_spec.op_begin;
	if (!p_node->run_order.is_empty() && (int)p_node->run_order.size() != op_total) {
		rows_only = false;
		alloc_failed = had_failed;
		return false; // the run is not what it was planned for: record it again
	}
	for (int k = 0; k < op_total; k++) {
		const int i = p_spec.op_begin + (p_node->run_order.is_empty() ? k : p_node->run_order[k]);
		_select_tables(i);
		const PaintOp &op = _op_at(i);
		switch (op.type) {
			case PAINT_BOX:
			case PAINT_OUTLINE:
			case PAINT_FOCUS_RING: {
				_draw_run_box(p_spec, i, op);
			} break;
			case PAINT_SHADOW:
				_draw_shadow(op);
				break;
			default:
				continue; // draws no row
		}
		if (track_repaints) {
			const Rect2 bounds = paint_op_bounds(*tree, op);
			if (bounds.size.x > 0.0f && bounds.size.y > 0.0f) {
				stats.repainted.push_back(bounds);
				stats.repainted_ops.push_back(i);
			}
		}
	}
	rows_only = false;
	const bool ok = !alloc_failed && next_row == p_node->row_start + p_node->row_count;
	alloc_failed = had_failed;
	if (!ok) {
		return false;
	}
	p_node->rows = p_spec.rows;
	if (record_digest) {
		p_node->rows_digest = _rows_digest(p_node->row_start, p_node->row_count);
		p_node->digest = hmix(p_node->cmd_digest, p_node->rows_digest);
	}
	stack.clear();
	stats.rows_rewritten++;
	return true;
}

// The bucket or the clip a spec was made for is drawn by this node.
void CanvasPainter::_bind_node(Node *p_node, const Spec &p_spec) {
	if (p_spec.bucket_id >= 0 && p_spec.bucket_id < (int)chunk_buckets.size()) {
		ChunkBucket &b = chunk_buckets[p_spec.bucket_id];
		b.parent = p_node->parent;
		if (p_spec.is_bucket_interior) {
			b.interior_node = p_node;
		} else {
			b.run_node = p_node;
			b.valid = true;
		}
	}
	if (p_spec.clip_id >= 0 && p_spec.clip_id < (int)chunk_clips.size()) {
		chunk_clips[p_spec.clip_id].node = p_node;
	}
	if (p_spec.layer_id >= 0 && p_spec.layer_id < (int)chunk_layers.size()) {
		chunk_layers[p_spec.layer_id].node = p_node;
	}
}

// A group that is kept with everything in it is not reconciled, and the buckets in it are new ones all the same: without their nodes, the
// next change inside the group could not be drawn in place and would go through the whole list.
void CanvasPainter::_bind_kept(Node *p_node, int p_spec) {
	int s = specs[p_spec].first_child;
	for (Node *child : p_node->children) {
		if (s < 0 || child->key != specs[s].key) {
			return; // Not what the content hash promised: such a bucket stays unbound, which is only slower.
		}
		_bind_node(child, specs[s]);
		if (specs[s].first_child >= 0) {
			_bind_kept(child, s);
		}
		s = specs[s].next;
	}
}

// Makes p_node's children the nodes of spec p_spec: nodes with the same key are kept, the rest are freed or recorded.
void CanvasPainter::_reconcile(Node *p_node, int p_spec) {
	LocalVector<Node *> old;
	for (Node *child : p_node->children) {
		old.push_back(child);
	}
	p_node->children.clear();
	LocalVector<uint8_t> taken;
	taken.resize(old.size());
	for (uint32_t i = 0; i < taken.size(); i++) {
		taken[i] = 0;
	}
	LocalVector<Node *> matched;
	LocalVector<int> spec_of;
	HashMap<uint64_t, LocalVector<int>> by_key;
	HashMap<uint64_t, LocalVector<int>> by_loose;
	bool indexed = false;
	bool loose_indexed = false;
	uint32_t cursor = 0;
	for (int s = specs[p_spec].first_child; s >= 0; s = specs[s].next) {
		const uint64_t key = specs[s].key;
		Node *match = nullptr;
		while (cursor < old.size() && taken[cursor]) {
			cursor++;
		}
		if (cursor < old.size() && old[cursor]->key == key) {
			match = old[cursor];
			taken[cursor] = 1;
			cursor++;
		} else if (old.size() > 0) {
			if (!indexed) {
				for (uint32_t i = 0; i < old.size(); i++) {
					if (!taken[i]) {
						by_key[old[i]->key].push_back((int)i);
					}
				}
				indexed = true;
			}
			if (LocalVector<int> *candidates = by_key.getptr(key)) {
				for (int idx : *candidates) {
					if (!taken[idx]) {
						taken[idx] = 1;
						match = old[idx];
						break;
					}
				}
			}
		}
		matched.push_back(match);
		spec_of.push_back(s);
	}
	// A scissor clip that changed its rectangle and nothing else is the same clip: the specs no node matched exactly are paired, in order,
	// with the nodes of their `loose` key that nobody matched (_apply_clip() gives it the new rectangle).
	for (uint32_t k = 0; k < matched.size(); k++) {
		const uint64_t loose = specs[spec_of[k]].loose;
		if (matched[k] || loose == 0) {
			continue;
		}
		if (!loose_indexed) {
			for (uint32_t i = 0; i < old.size(); i++) {
				if (!taken[i] && old[i]->loose != 0) {
					by_loose[old[i]->loose].push_back((int)i);
				}
			}
			loose_indexed = true;
		}
		if (LocalVector<int> *candidates = by_loose.getptr(loose)) {
			for (int idx : *candidates) {
				if (!taken[idx]) {
					taken[idx] = 1;
					matched[k] = old[idx];
					break;
				}
			}
		}
	}
	// Free before recording, so the rows of what goes can be taken by what comes. A run that goes keeps its item for a run that comes
	// (_recycle_run()): its rows are free at once, the item is cleared when a new run takes it, and what nobody takes is freed after.
	LocalVector<Node *> spare;
	for (uint32_t i = 0; i < old.size(); i++) {
		if (!taken[i]) {
			if (old[i]->kind == Node::RUN && old[i]->item.is_valid()) {
				_free_range(old[i]->row_start, old[i]->row_count);
				old[i]->row_start = 0;
				old[i]->row_count = 0;
				spare.push_back(old[i]);
			} else {
				_free_node(old[i]);
			}
		}
	}
	uint32_t spare_next = 0;
	RenderingServer *rs = RenderingServer::get_singleton();
	for (uint32_t k = 0; k < matched.size(); k++) {
		Node *node = matched[k];
		const Spec &spec = specs[spec_of[k]];
		if (node && (spec.kind == Node::CLIP || spec.kind == Node::LAYER) && node->content != spec.content && (_wants_ambient(p_node, spec) != 0) != (node->amb != nullptr)) {
			// What is inside a clip, or the filter's numbers, no longer let the runs draw it (or now do): the node is made again, as the other kind.
			_free_node(node);
			node = nullptr;
		}
		if (node) {
			if (spec.kind == Node::LAYER && node->params != spec.params) {
				_select_tables(spec.op_begin);
				_apply_layer(node, _op_at(spec.op_begin));
			}
			if (spec.kind == Node::CLIP && node->params != spec.params) {
				_select_tables(spec.op_begin);
				_apply_clip(node, _op_at(spec.op_begin));
				node->params = spec.params;
				node->key = spec.key;
			}
			if (spec.kind == Node::RUN && node->rows != spec.rows) {
				if (!_rewrite_rows(node, spec)) {
					_recycle_run(node, spec);
				}
				node->content = spec.content;
			} else if (node->content != spec.content) {
				_reconcile(node, spec_of[k]);
				node->content = spec.content;
				if (node->kind == Node::VIEWPORT) {
					_select_tables(spec.op_begin);
					const PaintOp &push = _op_at(spec.op_begin);
					if (node->kids != spec.kids) {
						node->kids = spec.kids;
						// What is drawn into a static plane's picture changed: render it again (once more).
						if (node->viewport.is_valid() && node->vp_static) {
							rs->viewport_set_update_mode(node->viewport, RSE::VIEWPORT_UPDATE_ONCE);
							stats.viewport_renders_armed++;
						}
					}
					if (push.x().viewport_index >= 0 && push.x().viewport_index < _viewports().size() && node->material_hash != _viewport_hash(_viewports()[push.x().viewport_index])) {
						_apply_viewport(node, _viewports()[push.x().viewport_index]);
					}
				}
				if (node->amb && node->amb->kind == Ambient::COLOR) {
					_select_tables(spec.op_begin);
					const PaintOp &push = _op_at(spec.op_begin);
					if (push.x().filter_index >= 0 && push.x().filter_index < _filters().size() && node->material_hash != _filters()[push.x().filter_index].hash) {
						// A filter that moves its numbers (a hover fading in): the matrix is sent again, nothing is recorded.
						_filter_folds(_filters()[push.x().filter_index], node->amb->matrix);
						node->material_hash = _filters()[push.x().filter_index].hash;
						if (record_digest) {
							node->digest = ambient_digest(node->amb->shape, node->amb->matrix);
						}
						for (RID &m : node->amb->materials) {
							if (m.is_valid()) {
								_send_ambient(*node->amb, m);
							}
						}
					}
				}
				if ((node->kind == Node::LAYER || node->kind == Node::BACKDROP || node->kind == Node::SHADER) && node->material.is_valid()) {
					_select_tables(spec.op_begin);
					const PaintOp &push = _op_at(spec.op_begin);
					if (push.x().mask_index >= 0 && push.x().mask_index < _masks().size()) {
						if (node->material_hash != _masks()[push.x().mask_index].hash) {
							_apply_mask(node, push, _masks()[push.x().mask_index]);
						}
					} else if (push.x().filter_index >= 0 && push.x().filter_index < _filters().size()) {
						if (node->material_hash != _filters()[push.x().filter_index].hash) {
							_apply_filter(node, _filters()[push.x().filter_index]);
						}
					} else if (push.resource_index >= 0 && push.resource_index < _materials().size() && node->material_hash != _materials()[push.resource_index].params_hash) {
						_apply_material(node, _materials()[push.resource_index]);
					}
				}
			} else {
				stats.kept++;
				if (spec.first_child >= 0) {
					_bind_kept(node, spec_of[k]);
				}
			}
		} else if (spec.kind == Node::RUN && spare_next < spare.size()) {
			node = _recycle_run(spare[spare_next++], spec);
		} else {
			node = _create_node(p_node, spec_of[k]);
		}
		node->parent = p_node;
		_bind_node(node, spec);
		if (node->index != (int)k) {
			// Sibling canvas items are sorted by draw index (unstable otherwise): keep the list's order.
			rs->canvas_item_set_draw_index(node->item, (int)k);
			node->index = (int)k;
		}
		p_node->children.push_back(node);
		if (alloc_failed) {
			// The caller starts again with a bigger texture. Nodes not reached yet are freed with the tree.
			for (uint32_t j = k + 1; j < matched.size(); j++) {
				if (matched[j]) {
					p_node->children.push_back(matched[j]);
				}
			}
			for (; spare_next < spare.size(); spare_next++) {
				_free_node(spare[spare_next]);
			}
			return;
		}
	}
	for (; spare_next < spare.size(); spare_next++) {
		_free_node(spare[spare_next]);
	}
}

// ---- Cutting the display list into nodes

int CanvasPainter::_add_spec(int p_parent, const Spec &p_spec) {
	const int idx = (int)specs.size();
	specs.push_back(p_spec);
	Spec &parent = specs[p_parent];
	if (parent.last_child >= 0) {
		specs[parent.last_child].next = idx;
	} else {
		parent.first_child = idx;
	}
	specs[p_parent].last_child = idx;
	return idx;
}

// A rounded clip (overflow: hidden with a border-radius) is a canvas group in clip mode: an offscreen pass per clip and a mask draw, which
// costs far more on the GPU than a scissor does (a HUD with three rounded progress bars: 0.34 of its 0.47 ms). Most of them clip content that
// never reaches a corner (a bar's label, a row of icons), where the mask changes nothing a scissor on the same rectangle would not. So a
// rounded clip whose content provably stays out of its four corner boxes is recorded as a scissor. Ink that cannot be bounded cheaply
// (layers, filters, outlines, vertical or animated text, text shadows, strokes, styleboxes) keeps the mask.
// Fills square_clips with 1 at the index of each such PAINT_PUSH_CLIP.
void CanvasPainter::_find_square_clips() {
	const int n = _op_count();
	square_clips.resize(n);
	for (int i = 0; i < n; i++) {
		square_clips[i] = 0;
	}
	struct Open {
		int op = 0;
		Rect2 ink;
		bool has_ink = false;
		bool bounded = true;
		Rect2 clip; // the clip's rectangle
		Rect2 reach; // _clip_ink() of what is inside
		bool holds = true; // nothing inside reaches past `clip`
	};
	LocalVector<Open> open;
	auto add = [&](const Rect2 &p_rect) {
		if (open.is_empty() || p_rect.size.x <= 0.0f || p_rect.size.y <= 0.0f) {
			return;
		}
		Open &o = open[open.size() - 1];
		o.ink = o.has_ink ? o.ink.merge(p_rect) : p_rect;
		o.has_ink = true;
	};
	auto unbounded = [&]() {
		for (Open &o : open) {
			o.bounded = false;
		}
	};
	auto reach = [&](const Rect2 &p_ink) {
		Open &o = open[open.size() - 1];
		if (p_ink.has_area()) {
			o.reach = o.reach.has_area() ? o.reach.merge(p_ink) : p_ink;
			o.holds = o.holds && _clip_holds(o.clip, p_ink);
		}
	};
	auto reach_of = [&](const PaintOp &p_op, int p_i) {
		if (!idle_clips || open.is_empty()) {
			return;
		}
		Rect2 ink;
		if (_clip_ink(p_op, ink, _by_glyphs(using_chunk_ops ? chunk_ops[p_i].chunk_id : INVALID_BOX) ? &open[open.size() - 1].clip : nullptr)) {
			reach(ink);
		} else {
			open[open.size() - 1].holds = false;
		}
	};
	for (int i = 0; i < n; i++) {
		const PaintOp &op = _op_at(i);
		switch (op.type) {
			case PAINT_PUSH_CLIP: {
				Open o;
				o.op = i;
				o.bounded = !op.force_mask && op.x().polygon_index < 0;
				o.clip = op.shape.rect;
				open.push_back(o);
			} break;
			case PAINT_POP_CLIP: {
				if (open.is_empty()) {
					break;
				}
				const Open o = open[open.size() - 1];
				open.resize(open.size() - 1);
				const PaintOp &push = _op_at(o.op);
				const Rect2 rect = push.shape.rect;
				bool square = o.bounded && push.shape.is_rounded();
				if (square && o.has_ink) {
					const Rect2 ink = o.ink.intersection(rect);
					Rect2 corners[4];
					clip_corners(push.shape, corners);
					for (int c = 0; c < 4 && square; c++) {
						square = !(corners[c].has_area() && ink.has_area() && ink.intersects(corners[c]));
					}
				}
				const bool idle = idle_clips && o.bounded && o.holds && (square || !push.shape.is_rounded());
				square_clips[o.op] = (square ? CLIP_SQUARE : 0) | (idle ? CLIP_IDLE : 0);
				square_clips[i] = idle ? CLIP_IDLE : 0;
				if (!open.is_empty()) {
					// A scissor that stays must lie within a clip around it that is left out, clear of its corners, as what changes inside
					// it later is not looked at against that one.
					if (idle_clips && !idle && !_hold_admits(_hold_inside(nullptr, _op_at(open[open.size() - 1].op).shape), snap_box_rect(rect))) {
						open[open.size() - 1].holds = false;
					}
					open[open.size() - 1].bounded = open[open.size() - 1].bounded && o.bounded;
					add(o.has_ink ? o.ink.intersection(rect) : Rect2());
					// What shows of the inside stays in this clip's rectangle, whether this scissor is left off or not.
					reach(o.reach.intersection(snap_box_rect(rect)));
				}
			} break;
			case PAINT_PUSH_LAYER:
			case PAINT_POP_LAYER:
			case PAINT_BACKDROP_FILTER:
			case PAINT_SHADER_IMAGE:
			case PAINT_OUTLINE:
			case PAINT_FOCUS_RING:
			case PAINT_STYLEBOX:
				unbounded();
				break;
			case PAINT_SLOT:
				break;
			case PAINT_TEXT: {
				if (open.is_empty()) {
					break;
				}
				bool ok = op.x().stroke_width <= 0.0f && op.x().fx_count == 0 && op.box != INVALID_BOX && (uint32_t)op.box < tree->boxes.size();
				if (ok) {
					const Box &box = tree->boxes[op.box];
					ok = op.text_fragment >= 0 && op.text_fragment < box.text_fragments.size();
					if (ok) {
						const TextFragment &frag = box.text_fragments[op.text_fragment];
						const ComputedStyle *style = frag.style() ? frag.style() : box.style;
						ok = frag.flow == FRAME_H && style && style->inherited_text().text_shadow.is_empty();
						if (ok) {
							add(frag.rect.grow(2.0f + MAX(Math::abs(op.x().text_shift.x), Math::abs(op.x().text_shift.y)))); // a glyph can reach a little past its line box
						}
					}
				}
				if (!ok) {
					unbounded();
				}
				reach_of(op, i);
			} break;
			default:
				reach_of(op, i);
				add(paint_op_bounds(*tree, op));
				break;
		}
	}
}

void CanvasPainter::_build_specs(const LayoutTree &p_tree, const DisplayList &p_list) {
	// Runs end where the op's own hash says so (about one op in 32, after at least 8), so the cuts find their places again
	// after an op is inserted or removed; and they end at RUN_MAX in any case.
	static const int RUN_MIN = 8;
	static const int RUN_MAX = 128;
	static const uint32_t SPAN_INK_MAX = 512; // where a span's companion ends because the ink after it is long (a hoisted box is tested against all of it)
	static const uint64_t RUN_MASK = 31;
	struct Frame {
		int spec = 0;
		int begin = -1;
		int end = -1;
		int count = 0;
		uint64_t key = 0;
		uint64_t acc = 0;
		bool nearest = false;
		bool fill = false; // the run is plain rectangles, drawn without the painter shader (_fill_eligible())
		bool simple = true; // every op so far is _simple_eligible(): the run takes the simple variant of the shader
		uint32_t hot = 0; // the ops of the run changed lately (_track_ops()): the group they belong to; a run of them is cut from the ones around it
		uint64_t rows = 0; // what the op rows of the run hold (Spec::rows)
		bool is_layer = false; // a PUSH_LAYER frame that can move the pixels of what is below it (_layer_keeps_pixels()): no box below it is drawn as a plain rectangle
	};
	int layers_open = 0;
	tree = &p_tree;
	list = &p_list;
	_find_square_clips();
	elided_clips = 0;
	hot_runs = 0;
	_track_ops();
	hoisted.resize(p_list.ops.size());
	for (uint32_t i = 0; i < hoisted.size(); i++) {
		hoisted[i] = 0;
	}
	// A span is the runs between two groups (a clip, a layer, a backdrop or a shader image). The interiors of the span's boxes that can move
	// before what is drawn around them go into one item of plain rectangles (a "companion", Spec::interiors) placed before the first run that
	// has one; the shader runs after it draw the rings. An interior may move there only when nothing drawn between the companion and the
	// box reaches it: run_ink is where those ops draw (from the run that got the companion on). Ink that cannot be bounded stops the
	// hoisting for the rest of the span.
	LocalVector<Rect2> run_ink;
	bool run_unbounded = false;
	bool run_hoists = false; // the run being built has a hoisted interior
	uint64_t run_hoist_key = 0; // what the hoisted ops of the run being built draw
	int span_comp = -1; // the spec of the span's companion, once it has one
	specs.clear();
	Spec root_spec;
	root_spec.kind = Node::ROOT;
	specs.push_back(root_spec);
	LocalVector<Frame> frames;
	frames.push_back(Frame());

	auto flush_run = [&]() {
		Frame &f = frames[frames.size() - 1];
		if (f.count == 0) {
			return;
		}
		if (run_hoists) {
			if (span_comp < 0) {
				Spec inner;
				inner.kind = Node::RUN;
				inner.fill = true;
				inner.interiors = true;
				inner.key = 0xA11D9ULL;
				inner.op_begin = f.begin;
				span_comp = _add_spec(f.spec, inner);
			}
			Spec &inner = specs[span_comp];
			inner.key = hmix(inner.key, run_hoist_key);
			inner.op_end = f.end;
		}
		if (span_comp < 0) {
			run_ink.clear(); // what the span drew so far comes before the companion
			run_unbounded = false;
		}
		run_hoists = false;
		run_hoist_key = 0;
		Spec run;
		run.kind = Node::RUN;
		const bool simple = f.simple && !f.fill;
		run.key = hmix(f.key, f.nearest ? (simple ? 0xA11D2 : 0xA11CF) : (f.fill ? 0xA11D0 : (simple ? 0xA11D1 : 0xA11CE)));
		run.nearest = f.nearest;
		run.fill = f.fill;
		run.simple = simple;
		run.in_layer = layers_open > 0;
		run.rows = f.rows;
		hot_runs += f.hot != 0 ? 1 : 0;
		run.content = hmix(run.key, run.rows);
		run.op_begin = f.begin;
		run.op_end = f.end;
		_add_spec(f.spec, run);
		f.acc = hmix(f.acc, run.content);
		f.begin = -1;
		f.count = 0;
		f.key = 0;
		f.rows = 0;
	};
	auto close_span = [&]() {
		if (span_comp >= 0) {
			Spec &inner = specs[span_comp];
			inner.content = inner.key;
			Frame &f = frames[frames.size() - 1];
			f.acc = hmix(f.acc, inner.content);
			span_comp = -1;
		}
		run_ink.clear();
		run_unbounded = false;
	};
	auto close_group = [&]() {
		flush_run();
		close_span();
		const Frame f = frames[frames.size() - 1];
		frames.resize(frames.size() - 1);
		layers_open -= f.is_layer ? 1 : 0;
		Spec &group = specs[f.spec];
		group.kids = f.acc;
		group.content = hmix(hmix(hmix(group.key, group.params), group.extra), f.acc);
		Frame &parent = frames[frames.size() - 1];
		parent.acc = hmix(parent.acc, group.content);
	};

	for (int i = 0; i < p_list.ops.size(); i++) {
		const PaintOp &op = p_list.ops[i];
		if ((square_clips[i] & CLIP_IDLE) && (op.type == PAINT_PUSH_CLIP || op.type == PAINT_POP_CLIP)) {
			// Left out: the run goes on across it (a run records nothing for a clip op, as for the empty pair after an <img>).
			elided_clips += op.type == PAINT_PUSH_CLIP ? 1 : 0;
			continue;
		}
		switch (op.type) {
			case PAINT_SLOT:
				break;
			case PAINT_PUSH_CLIP:
			case PAINT_PUSH_LAYER: {
				flush_run();
				close_span();
				Spec group;
				group.kind = op.type == PAINT_PUSH_CLIP ? Node::CLIP : (op.x().viewport_index >= 0 ? Node::VIEWPORT : Node::LAYER);
				group.key = hmix(_hash_op(op), (uint64_t)group.kind);
				if (op.type == PAINT_PUSH_CLIP && (square_clips[i] & CLIP_SQUARE)) {
					group.square = true;
					group.key = hmix(group.key, 0x5C1A5ULL);
				}
				if (op.type == PAINT_PUSH_CLIP && _clip_is_scissor(op, group.square)) {
					// A scissor is only its rectangle: a clip that is resized (a bar that fills) and nothing else keeps its item and what is
					// inside it (_reconcile() pairs it by `loose` when no node has its exact key), and the rectangle is a param of the node,
					// as a layer's transform is (_apply_clip()).
					group.loose = hmix(hmix(0x5C155D0ULL, (uint64_t)group.kind), group.square ? 0x5C1A5ULL : 0);
					group.params = hbytes(0x5C155ULL, &op.shape.rect, sizeof(Rect2));
				}
				if (op.type == PAINT_PUSH_LAYER) {
					group.params = _layer_params(op);
					if (op.x().viewport_index >= 0 && op.x().viewport_index < p_list.viewports.size()) {
						group.extra = _viewport_hash(p_list.viewports[op.x().viewport_index]);
					} else if (op.x().filter_index >= 0 && op.x().filter_index < p_list.filters.size()) {
						group.extra = p_list.filters[op.x().filter_index].hash;
					} else if (op.x().mask_index >= 0 && op.x().mask_index < p_list.masks.size()) {
						group.extra = p_list.masks[op.x().mask_index].hash;
					} else if (op.resource_index >= 0 && op.resource_index < p_list.materials.size()) {
						group.extra = p_list.materials[op.resource_index].params_hash;
					}
				}
				group.op_begin = i;
				group.op_end = i + 1;
				Frame f;
				f.spec = _add_spec(frames[frames.size() - 1].spec, group);
				f.is_layer = op.type == PAINT_PUSH_LAYER && !_layer_keeps_pixels(op);
				layers_open += f.is_layer ? 1 : 0;
				frames.push_back(f);
			} break;
			case PAINT_BACKDROP_FILTER: {
				flush_run();
				close_span();
				Spec backdrop;
				backdrop.kind = Node::BACKDROP;
				backdrop.key = hmix(_hash_op(op), (uint64_t)backdrop.kind);
				backdrop.extra = op.x().filter_index >= 0 && op.x().filter_index < p_list.filters.size() ? p_list.filters[op.x().filter_index].hash : 0;
				backdrop.content = hmix(backdrop.key, backdrop.extra);
				backdrop.op_begin = i;
				backdrop.op_end = i + 1;
				Frame &f = frames[frames.size() - 1];
				_add_spec(f.spec, backdrop);
				f.acc = hmix(f.acc, backdrop.content);
			} break;
			case PAINT_SHADER_IMAGE: {
				flush_run();
				close_span();
				Spec shader;
				shader.kind = Node::SHADER;
				shader.key = hmix(_hash_op(op), (uint64_t)shader.kind);
				shader.extra = op.resource_index >= 0 && op.resource_index < p_list.materials.size() ? p_list.materials[op.resource_index].params_hash : 0;
				shader.content = hmix(shader.key, shader.extra);
				shader.op_begin = i;
				shader.op_end = i + 1;
				Frame &f = frames[frames.size() - 1];
				_add_spec(f.spec, shader);
				f.acc = hmix(f.acc, shader.content);
			} break;
			case PAINT_POP_CLIP:
			case PAINT_POP_LAYER:
				if (frames.size() > 1) {
					close_group();
				}
				break;
			default: {
				const uint64_t h = _hash_op(op);
				Frame &f = frames[frames.size() - 1];
				// A run is drawn by one canvas item, whose texture filter is one: images that sample nearest get runs of their own.
				const bool nearest = op.type == PAINT_IMAGE && op.nearest;
				const bool fill = layers_open == 0 && _fill_eligible(op);
				const bool simple = !fill && _simple_eligible(op);
				const uint32_t hot_op = op_hot[i];
				if (f.count > 0 && (f.nearest != nearest || f.fill != fill || f.simple != simple || hot_op != f.hot)) { // a group of hot ops is a run of its own
					flush_run();
				}
				if (f.count == 0 && run_ink.size() > SPAN_INK_MAX) {
					close_span(); // a long span: what a box is checked against stays short, the next companion starts after this
				}
				f.nearest = nearest;
				f.fill = fill;
				f.simple = simple;
				f.hot = hot_op;
				if (f.count == 0) {
					f.begin = i;
				}
				f.end = i + 1;
				f.count++;
				uint64_t key_h = h; // what the run of the op's companion (a hoisted interior) draws
				Rect2 inner;
				const bool splits = !fill && layers_open == 0 && _box_interior(op, inner);
				bool hoist = splits && !run_unbounded && _drawn_apart(inner);
				for (uint32_t k = 0; hoist && k < run_ink.size(); k++) {
					hoist = !run_ink[k].intersects(inner);
				}
				Rect2 ink;
				if (hoist) {
					hoisted[i] = 1;
					run_hoists = true;
					// What the interior's rectangle draws: where, and in which colour (the rest of the box is the ring's, and its rows').
					key_h = hbytes(hbytes(hfloat(hmix(0x401C0DEULL, (uint64_t)op.type), render_scale), &inner, sizeof(Rect2)), &op.color, sizeof(Color));
					run_hoist_key = hmix(run_hoist_key, key_h);
					Rect2 strips[4];
					const int n = _ring_strips(snap_box_rect(op.shape.rect).grow(1.0f), inner, strips);
					for (int k = 0; k < n; k++) {
						run_ink.push_back(strips[k]);
					}
				} else if (!_ink_bounds(op, ink)) {
					run_unbounded = true;
				} else if (ink.size.x > 0.0f && ink.size.y > 0.0f) {
					run_ink.push_back(ink);
				}
				// Boxes and shadows of a shader run: the key holds the quads, the rows' key the numbers they address.
				uint64_t cmd_h = key_h;
				if (!fill && (op.type == PAINT_BOX || op.type == PAINT_OUTLINE || op.type == PAINT_FOCUS_RING || op.type == PAINT_SHADOW)) {
					cmd_h = _hash_op_commands(op, h, splits ? &inner : nullptr);
					if (splits && !hoist) {
						cmd_h = hmix(cmd_h, SPLIT_IN_PLACE);
					}
					f.rows = hmix(f.rows, h);
				}
				f.key = hmix(f.key, cmd_h);
				if (f.count >= RUN_MAX || (hot_op == 0 && f.count >= RUN_MIN && (cmd_h >> 7 & RUN_MASK) == 0)) {
					flush_run();
				}
			} break;
		}
	}
	// Anything left open (an unbalanced list) closes with the replay.
	while (frames.size() > 1) {
		close_group();
	}
	flush_run();
	close_span();
	Frame &top = frames[0];
	specs[0].content = hmix(top.acc, 0x2007);
}

// ---- Chunk-aware spec building and O(changed_chunks) fast path (task 397 part c)

bool CanvasPainter::_ops_range_is_bucketable(const DisplayChunk *p_c, uint32_t p_begin, uint32_t p_end, int p_layers_open, bool &r_nearest, bool &r_fill, bool &r_simple) const {
	if (!p_c || p_begin >= p_end || p_end > p_c->ops.size() || (int)(p_end - p_begin) > BUCKET_MAX_OPS) {
		return false;
	}
	active_tables = p_c->tables;
	bool has_draw = false;
	for (uint32_t i = p_begin; i < p_end; i++) {
		const PaintOp &op = p_c->ops[i];
		switch (op.type) {
			case PAINT_PUSH_CLIP:
				if (i + 1 < p_end && p_c->ops[i + 1].type == PAINT_POP_CLIP) {
					// A clip with nothing inside (an <img> has one after its picture) clips nothing: it draws nothing and
					// must not cut the run the picture is in.
					i++;
					continue;
				}
				return false;
			case PAINT_POP_CLIP:
			case PAINT_PUSH_LAYER:
			case PAINT_POP_LAYER:
			case PAINT_BACKDROP_FILTER:
			case PAINT_SHADER_IMAGE:
			case PAINT_SLOT:
				return false;
			default:
				break;
		}
		const bool nearest = op.type == PAINT_IMAGE && op.nearest;
		const bool fill = p_layers_open == 0 && _fill_eligible(op);
		const bool simple = !fill && _simple_eligible(op);
		if (!has_draw) {
			r_nearest = nearest;
			r_fill = fill;
			r_simple = simple;
			has_draw = true;
		} else if (nearest != r_nearest || fill != r_fill || simple != r_simple) {
			return false;
		}
	}
	return has_draw;
}

bool CanvasPainter::_chunk_slice_is_bucketable(const DisplayChunk *p_c, uint32_t p_item_idx, int p_layers_open, bool &r_nearest, bool &r_fill, bool &r_simple) const {
	if (!p_c || p_c->ops.is_empty() || (int)p_c->ops.size() > BUCKET_MAX_OPS) {
		return false;
	}
	// Require strictly one ChunkItem::OPS slice spanning all of p_c->ops, so the chunk maps 1-to-1 to at most one bucket.
	if (p_c->items.size() != p_c->child_chunk_count + 1 || p_item_idx >= p_c->items.size()) {
		return false;
	}
	const ChunkItem &it = p_c->items[p_item_idx];
	if (it.kind != ChunkItem::OPS || it.begin != 0 || it.end != p_c->ops.size()) {
		return false;
	}
	return _ops_range_is_bucketable(p_c, 0, p_c->ops.size(), p_layers_open, r_nearest, r_fill, r_simple);
}

bool CanvasPainter::_chunk_wrapped_layer_is_bucketable(const DisplayChunk *p_c, int p_layers_open, bool &r_nearest, bool &r_fill, bool &r_simple, uint64_t &r_wrapper_hash) const {
	if (!p_c || p_c->child_chunk_count > 0 || p_c->items.size() != 1) {
		return false;
	}
	const uint32_t len = p_c->ops.size();
	if (len < 3 || (int)(len - 2) > BUCKET_MAX_OPS) {
		return false;
	}
	const PaintOp &push = p_c->ops[0];
	const PaintOp &pop = p_c->ops[len - 1];
	if (push.type != PAINT_PUSH_LAYER || pop.type != PAINT_POP_LAYER) {
		return false;
	}
	if (!_ops_range_is_bucketable(p_c, 1, len - 1, p_layers_open, r_nearest, r_fill, r_simple)) {
		return false;
	}
	active_tables = p_c->tables;
	uint64_t wh = hmix(0x1A7E2001ULL, _hash_op(push)); // without its transform and opacity, which its item takes in place (_layer_params())
	if (push.x().viewport_index >= 0 && push.x().viewport_index < _viewports().size()) {
		wh = hmix(wh, _viewport_hash(_viewports()[push.x().viewport_index]));
	} else if (push.x().filter_index >= 0 && push.x().filter_index < _filters().size()) {
		wh = hmix(wh, _filters()[push.x().filter_index].hash);
	} else if (push.x().mask_index >= 0 && push.x().mask_index < _masks().size()) {
		wh = hmix(wh, _masks()[push.x().mask_index].hash);
	} else if (push.resource_index >= 0 && push.resource_index < _materials().size()) {
		wh = hmix(wh, _materials()[push.resource_index].params_hash);
	}
	wh = hmix(wh, _hash_op(pop));
	r_wrapper_hash = wh ? wh : 1;
	return true;
}

// The ops of a chunk and of the chunks inside it, in painting order.
void CanvasPainter::_walk_chunk(const DisplayList &p_list, const DisplayChunk *p_chunk, LocalVector<ChunkOpRef> &r_ops) {
	struct WalkFrame {
		const DisplayChunk *chunk;
		uint32_t item_idx;
	};
	LocalVector<WalkFrame> walk;
	walk.push_back({ p_chunk, 0 });
	while (!walk.is_empty()) {
		WalkFrame &wf = walk[walk.size() - 1];
		if (wf.item_idx >= wf.chunk->items.size()) {
			walk.resize(walk.size() - 1);
			continue;
		}
		const uint32_t cur_item_idx = wf.item_idx++;
		const ChunkItem it = wf.chunk->items[cur_item_idx];
		if (it.kind == ChunkItem::OPS) {
			for (uint32_t k = it.begin; k < it.end; k++) {
				r_ops.push_back({ wf.chunk, k, wf.chunk->box, cur_item_idx });
			}
		} else {
			const BoxId cid = it.begin;
			const DisplayChunk *child = _chunk(p_list, cid);
			if (child) {
				walk.push_back({ child, 0 });
			}
		}
	}
}

// How many ops a chunk draws before the clip it opens, or -1 when it is not [draws, PUSH_CLIP, children or draws, POP_CLIP] (struct ChunkClip).
int CanvasPainter::_clip_chunk_lead(const DisplayChunk *p_c) {
	if (!p_c || p_c->items.is_empty() || p_c->ops.size() < 2 || (int)p_c->ops.size() > 2 * BUCKET_MAX_OPS) {
		return -1;
	}
	const uint32_t last = p_c->ops.size() - 1;
	uint32_t lead = 0;
	while (lead < last && p_c->ops[lead].type != PAINT_PUSH_CLIP) {
		lead++;
	}
	const ChunkItem &first = p_c->items[0];
	if (lead == last || p_c->ops[last].type != PAINT_POP_CLIP || first.kind != ChunkItem::OPS || first.begin != 0 || first.end < lead + 1) {
		return -1;
	}
	if (last > lead + 1 && (p_c->items.size() != 1 || p_c->child_chunk_count > 0)) {
		return -1; // draws of its own and child chunks inside the clip
	}
	return (int)lead;
}

// What has to stay for a clip to be changed in place: how the chunk's ops and children are laid out, and what the clip is besides its shape.
uint64_t CanvasPainter::_clip_chunk_layout(const DisplayChunk *p_c, int p_lead) const {
	const PaintOp &push = p_c->ops[p_lead];
	uint64_t h = hmix(hmix(0xC11BC4A2ULL, (uint64_t)p_lead), (uint64_t)push.shape.is_rounded() | ((uint64_t)push.force_mask << 1) | ((uint64_t)(push.x().polygon_index >= 0) << 2));
	for (uint32_t i = 0; i < p_c->items.size(); i++) {
		const ChunkItem &it = p_c->items[i];
		h = hmix(h, ((uint64_t)it.kind << 60) | ((uint64_t)it.begin << 30) | it.end);
	}
	return h;
}

// A bucket that was just fed, whose first op is chunk_ops[p_begin]: what a later grouping needs to take it over.
void CanvasPainter::_note_bucket_drawn(ChunkBucket &r_bucket, int p_begin) {
	int at = p_begin;
	r_bucket.hoists.clear();
	for (BucketSlice &s : r_bucket.slices) {
		bool known = true;
		for (uint32_t k = s.op_begin; k < s.op_end; k++, at++) {
			const ChunkOpRef &ref = chunk_ops[at];
			known = known && ref.chunk->ops[ref.op_index].paint_hash != 0; // (0: the hash takes in something the chunk does not hold)
			if (r_bucket.has_interiors) {
				r_bucket.hoists.push_back(hoisted[at]);
			}
		}
		s.drawn = known ? chunk_ops[at - 1].chunk->version : 0;
	}
}

// The bucket of the last replay that starts with the chunk whose ops begin at p_op, when all of it follows here as it was; or -1.
int CanvasPainter::_old_bucket_at(int p_op, const DisplayChunk *p_c, int p_layers_open) const {
	if (old_unchanged.is_empty() || p_c->box >= chunk_to_bucket.size()) {
		return -1;
	}
	const int32_t bid = chunk_to_bucket[p_c->box];
	if (bid < 0 || (uint32_t)bid >= old_unchanged.size() || !old_unchanged[bid]) {
		return -1;
	}
	const ChunkBucket &b = old_buckets[bid];
	if (b.layers_open != p_layers_open) {
		return -1;
	}
	int at = p_op;
	for (const BucketSlice &s : b.slices) {
		if (at >= (int)chunk_ops.size() || chunk_ops[at].chunk->box != s.chunk || chunk_ops[at].op_index != 0 || chunk_ops[at].item_idx != s.item_idx || chunk_ops[at].chunk->ops.size() != s.op_end) {
			return -1;
		}
		at += (int)s.op_end;
	}
	return bid;
}

// What _build_specs_chunks() carries from one op to the next: the groups open (clips, layers), the run being made and the ink it covers.
struct CanvasPainter::SpecsFold {
	struct Frame {
		int spec = 0;
		int begin = -1;
		int end = -1;
		int count = 0;
		uint64_t key = 0;
		uint64_t acc = 0;
		bool nearest = false;
		bool fill = false;
		bool simple = true;
		uint32_t hot = 0;
		uint64_t rows = 0;
		bool is_layer = false;
		bool is_rounded_clip = false;
		int bucket_id = -1;
		int clip_id = -1;
	};
	int n = 0; // ops in chunk_ops
	int layers_open = 0;
	int rounded_clips_open = 0;
	LocalVector<Frame> frames;
	LocalVector<Rect2> run_ink;
	bool run_unbounded = false;
	bool run_hoists = false;
	uint64_t run_hoist_key = 0;
	int span_comp = -1;
	int pending_clip = -1; // the chunk_clips entry whose PUSH_CLIP is the next op
};

// What the ops of a chunk are drawn as (the answers of the is_bucketable() checks).
struct CanvasPainter::SpecsKind {
	bool nearest = false;
	bool fill = false;
	bool simple = false;
};

static const int SPECS_RUN_MIN = 8;
static const int SPECS_RUN_MAX = 128;
static const uint32_t SPECS_SPAN_INK_MAX = 512;
static const uint64_t SPECS_RUN_MASK = 31;

static bool specs_op_of_clip_body(const DisplayChunk *p_c, uint32_t p_op) {
	return p_op > 0 && p_op + 1 < p_c->ops.size() && p_c->ops[p_op - 1].type == PAINT_PUSH_CLIP;
}

// The clip a bucket inside one rounded clip answers to: the innermost frame's that opened it.
int CanvasPainter::_specs_rounded_clip_id(const SpecsFold &s) const {
	for (int k = (int)s.frames.size() - 1; k > 0 && s.rounded_clips_open == 1; k--) {
		if (s.frames[k].is_rounded_clip) {
			return s.frames[k].clip_id;
		}
	}
	return -1;
}

bool CanvasPainter::_specs_last_slice_whole(const SpecsFold &s) const {
	const ChunkBucket &cb = chunk_buckets[s.frames[s.frames.size() - 1].bucket_id];
	return cb.slices[cb.slices.size() - 1].whole;
}

// The run being made becomes a node (and the interiors of its boxes, a node inside it).
void CanvasPainter::_specs_flush_run(SpecsFold &s) {
	SpecsFold::Frame &f = s.frames[s.frames.size() - 1];
	if (f.count == 0) {
		f.bucket_id = -1;
		return;
	}
	if (s.run_hoists) {
		if (s.span_comp < 0) {
			Spec inner;
			inner.kind = Node::RUN;
			inner.fill = true;
			inner.interiors = true;
			inner.key = 0xA11D9ULL;
			inner.op_begin = f.begin;
			inner.bucket_id = f.bucket_id;
			inner.is_bucket_interior = f.bucket_id >= 0;
			s.span_comp = _add_spec(f.spec, inner);
		}
		Spec &inner = specs[s.span_comp];
		inner.key = hmix(inner.key, s.run_hoist_key);
		inner.op_end = f.end;
		if (f.bucket_id >= 0) {
			chunk_buckets[f.bucket_id].has_interiors = true;
		}
	}
	if (s.span_comp < 0) {
		s.run_ink.clear();
		s.run_unbounded = false;
	}
	s.run_hoists = false;
	s.run_hoist_key = 0;
	Spec run;
	run.kind = Node::RUN;
	const bool simple = f.simple && !f.fill;
	run.key = hmix(f.key, f.nearest ? (simple ? 0xA11D2 : 0xA11CF) : (f.fill ? 0xA11D0 : (simple ? 0xA11D1 : 0xA11CE)));
	run.nearest = f.nearest;
	run.fill = f.fill;
	run.simple = simple;
	run.in_layer = s.layers_open > 0;
	run.rows = f.rows;
	hot_runs += f.hot != 0 ? 1 : 0;
	run.content = hmix(run.key, run.rows);
	run.op_begin = f.begin;
	run.op_end = f.end;
	run.bucket_id = f.bucket_id;
	run.is_bucket_interior = false;
	_add_spec(f.spec, run);
	if (f.bucket_id >= 0 && chunk_buckets[f.bucket_id].part == ChunkBucket::PART_CHUNK && !chunk_buckets[f.bucket_id].wrapped_layer) {
		_note_bucket_drawn(chunk_buckets[f.bucket_id], f.begin);
	}
	f.acc = hmix(f.acc, run.content);
	f.begin = -1;
	f.count = 0;
	f.key = 0;
	f.rows = 0;
	f.bucket_id = -1;
}

// The span of interiors ends: its node's content is what it was made of.
void CanvasPainter::_specs_close_span(SpecsFold &s) {
	if (s.span_comp >= 0) {
		Spec &inner = specs[s.span_comp];
		inner.content = inner.key;
		SpecsFold::Frame &f = s.frames[s.frames.size() - 1];
		f.acc = hmix(f.acc, inner.content);
		s.span_comp = -1;
	}
	s.run_ink.clear();
	s.run_unbounded = false;
}

// A clip or layer ends: its node's content is what its children made.
void CanvasPainter::_specs_close_group(SpecsFold &s) {
	_specs_flush_run(s);
	_specs_close_span(s);
	const SpecsFold::Frame f = s.frames[s.frames.size() - 1];
	s.frames.resize(s.frames.size() - 1);
	s.layers_open -= f.is_layer ? 1 : 0;
	s.rounded_clips_open -= f.is_rounded_clip ? 1 : 0;
	Spec &group = specs[f.spec];
	group.kids = f.acc;
	group.content = hmix(hmix(hmix(group.key, group.params), group.extra), f.acc);
	SpecsFold::Frame &parent = s.frames[s.frames.size() - 1];
	parent.acc = hmix(parent.acc, group.content);
}

// One draw op joins the run being made: its hash, its rows and the ink it covers; the interior of a box is taken out of the run where it can be.
void CanvasPainter::_specs_feed_draw_op(SpecsFold &s, int p_i, bool p_nearest, bool p_fill, bool p_simple, uint32_t p_hot_op, bool p_allow_mask_cut, bool p_whole) {
	_select_tables(p_i);
	const PaintOp &op = _op_at(p_i);
	const uint64_t h = _hash_op(op);
	SpecsFold::Frame &f = s.frames[s.frames.size() - 1];
	f.nearest = p_nearest;
	f.fill = p_fill;
	f.simple = p_simple;
	f.hot = p_hot_op;
	if (f.count == 0) {
		f.begin = p_i;
	}
	f.end = p_i + 1;
	f.count++;
	if (op.type == PAINT_PUSH_CLIP || op.type == PAINT_POP_CLIP) {
		// An empty clip pair inside a run (_ops_range_is_bucketable): nothing is drawn, nothing is in the way.
		f.key = hmix(f.key, h);
		return;
	}
	uint64_t key_h = h;
	Rect2 inner;
	const bool splits = !p_fill && s.layers_open == 0 && _box_interior(op, inner);
	bool hoist = splits && !p_whole && !s.run_unbounded && _drawn_apart(inner);
	for (uint32_t k = 0; hoist && k < s.run_ink.size(); k++) {
		hoist = !s.run_ink[k].intersects(inner);
	}
	Rect2 ink;
	if (hoist) {
		hoisted[p_i] = 1;
		s.run_hoists = true;
		key_h = hbytes(hbytes(hfloat(hmix(0x401C0DEULL, (uint64_t)op.type), render_scale), &inner, sizeof(Rect2)), &op.color, sizeof(Color));
		s.run_hoist_key = hmix(s.run_hoist_key, key_h);
		Rect2 strips[4];
		const int ns = _ring_strips(snap_box_rect(op.shape.rect).grow(1.0f), inner, strips);
		for (int k = 0; k < ns; k++) {
			s.run_ink.push_back(strips[k]);
		}
	} else if (!_ink_bounds(op, ink)) {
		s.run_unbounded = true;
	} else if (ink.size.x > 0.0f && ink.size.y > 0.0f) {
		s.run_ink.push_back(ink);
	}
	uint64_t cmd_h = key_h;
	if (!p_fill && (op.type == PAINT_BOX || op.type == PAINT_OUTLINE || op.type == PAINT_FOCUS_RING || op.type == PAINT_SHADOW)) {
		cmd_h = _hash_op_commands(op, h, splits ? &inner : nullptr);
		if (splits && !hoist) {
			cmd_h = hmix(cmd_h, SPLIT_IN_PLACE);
		}
		f.rows = hmix(f.rows, h);
	}
	f.key = hmix(f.key, cmd_h);
	if (p_allow_mask_cut && (f.count >= SPECS_RUN_MAX || (p_hot_op == 0 && f.count >= SPECS_RUN_MIN && (cmd_h >> 7 & SPECS_RUN_MASK) == 0))) {
		_specs_flush_run(s);
	}
}

// A chunk the painter cut into pieces (a hot chunk, _cut_chunk()): each piece is a bucket of its own.
bool CanvasPainter::_specs_cut_chunk(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind, int p_len) {
	const int len = p_len;
	SpecsFold::Frame &f = s.frames[s.frames.size() - 1];
	bool &c_nearest = r_kind.nearest;
	bool &c_fill = r_kind.fill;
	bool &c_simple = r_kind.simple;
	if (!cut_chunks.is_empty() && cut_chunks.has(c->box)) {
		LocalVector<uint32_t> starts;
		_cut_chunk(c, starts);
		if (starts.size() > 1) {
			const int first = (int)chunk_buckets.size();
			for (uint32_t k = 0; k < starts.size(); k++) {
				const uint32_t begin = starts[k];
				const uint32_t end = k + 1 < starts.size() ? starts[k + 1] : (uint32_t)len;
				_specs_flush_run(s);
				_specs_close_span(s);
				ChunkBucket cb;
				cb.layers_open = s.layers_open;
				cb.part = ChunkBucket::PART_PIECE;
				cb.piece_first = first;
				cb.pieces = (int)starts.size();
				cb.piece_ops = (uint32_t)len;
				cb.inside_rounded_clip = s.rounded_clips_open > 0;
				cb.clip_id = _specs_rounded_clip_id(s);
				cb.nearest = c_nearest;
				cb.fill = c_fill;
				cb.simple = c_simple;
				cb.slices.push_back(BucketSlice(c->box, ref.item_idx, begin, end));
				cb.slices[0].alone = true;
				cb.slices[0].whole = _draws_whole(c, begin, end);
				f.bucket_id = (int)chunk_buckets.size();
				chunk_buckets.push_back(cb);
				for (uint32_t o = begin; o < end; o++) {
					_specs_feed_draw_op(s, i + (int)o, c_nearest, c_fill, c_simple, 0, false, _specs_last_slice_whole(s));
				}
			}
			_specs_flush_run(s);
			_specs_close_span(s);
			i += len;
			return true;
		}
	}
	return false;
}

// A bucket of the last replay whose chunks did not change is taken over as it was.
bool CanvasPainter::_specs_take_old_bucket(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind, int p_len) {
	const int len = p_len;
	SpecsFold::Frame &f = s.frames[s.frames.size() - 1];
	bool &c_nearest = r_kind.nearest;
	bool &c_fill = r_kind.fill;
	bool &c_simple = r_kind.simple;
	const int old = s.rounded_clips_open == 0 ? _old_bucket_at(i, c, s.layers_open) : -1;
	if (old >= 0) {
		// Taken over where a new grouping would start a bucket too, and end it at the same chunk, so the items stay those of a fresh replay.
		ChunkBucket &ob = old_buckets[old];
		const int max_chunks = small_buckets ? BUCKET_MAX_CHUNKS_SMALL : BUCKET_MAX_CHUNKS;
		bool starts = f.count == 0 && s.span_comp < 0 && s.run_ink.is_empty() && !s.run_unbounded;
		if (f.count > 0 && f.bucket_id >= 0) {
			starts = f.nearest != c_nearest || f.fill != c_fill || f.simple != c_simple || (int)chunk_buckets[f.bucket_id].slices.size() >= max_chunks || f.count + len > BUCKET_MAX_OPS || !_bucket_takes(chunk_buckets[f.bucket_id], c->box);
		}
		int total = 0;
		for (const BucketSlice &slice : ob.slices) {
			total += (int)(slice.op_end - slice.op_begin);
		}
		const int after = i + total;
		for (uint32_t k = 0; starts && !lone_chunks.is_empty() && ob.slices.size() > 1 && k < ob.slices.size(); k++) {
			starts = !lone_chunks.has(ob.slices[k].chunk);
		}
		if (starts && (int)ob.slices.size() < max_chunks && after < s.n && chunk_ops[after].op_index == 0) {
			const DisplayChunk *nc = chunk_ops[after].chunk;
			bool n_nearest = false, n_fill = false, n_simple = false;
			starts = !(nc && total + (int)nc->ops.size() <= BUCKET_MAX_OPS && _chunk_slice_is_bucketable(nc, chunk_ops[after].item_idx, s.layers_open, n_nearest, n_fill, n_simple) && n_nearest == c_nearest && n_fill == c_fill && n_simple == c_simple && _bucket_takes(ob, nc->box));
		}
		if (starts) {
			_specs_flush_run(s);
			_specs_close_span(s);
			const int bid = (int)chunk_buckets.size();
			Spec run;
			run.kind = Node::RUN;
			if (ob.has_interiors) {
				for (uint32_t k = 0; k < ob.hoists.size(); k++) {
					hoisted[i + k] = ob.hoists[k];
				}
				Spec inner;
				inner.kind = Node::RUN;
				inner.fill = true;
				inner.interiors = true;
				inner.key = ob.interior_node->key;
				inner.content = inner.key;
				inner.op_begin = i;
				inner.op_end = after;
				inner.bucket_id = bid;
				inner.is_bucket_interior = true;
				_add_spec(f.spec, inner);
			}
			run.key = ob.run_node->key;
			run.rows = ob.run_node->rows;
			run.content = hmix(run.key, run.rows);
			run.nearest = ob.nearest;
			run.fill = ob.fill;
			run.simple = ob.simple && !ob.fill;
			run.in_layer = ob.layers_open > 0;
			run.op_begin = i;
			run.op_end = after;
			run.bucket_id = bid;
			_add_spec(f.spec, run);
			f.acc = hmix(f.acc, run.content);
			if (ob.has_interiors) {
				f.acc = hmix(f.acc, ob.interior_node->key);
			}
			ob.valid = false; // until _reconcile() has matched its nodes
			ob.run_node = nullptr;
			ob.interior_node = nullptr;
			ob.parent = nullptr;
			chunk_buckets.push_back(ob);
			old_unchanged[old] = 0;
			buckets_reused++;
			i = after;
			return true;
		}
	}
	return false;
}

// A chunk joins the bucket being made, or starts a new one.
void CanvasPainter::_specs_open_bucket(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind, int p_len) {
	const int len = p_len;
	SpecsFold::Frame &f = s.frames[s.frames.size() - 1];
	bool &c_nearest = r_kind.nearest;
	bool &c_fill = r_kind.fill;
	bool &c_simple = r_kind.simple;
	bool carried_prior_ink = false;
	if (f.count > 0 && f.bucket_id < 0) {
		if (s.layers_open == 0 && f.count < SPECS_RUN_MIN && s.span_comp < 0 && f.nearest == c_nearest && f.fill == c_fill && f.simple == c_simple) {
			LocalVector<Rect2> saved_ink = std::move(s.run_ink);
			bool saved_unbounded = s.run_unbounded;
			_specs_flush_run(s);
			_specs_close_span(s);
			s.run_ink = std::move(saved_ink);
			s.run_unbounded = saved_unbounded;
			carried_prior_ink = !s.run_ink.is_empty() || s.run_unbounded;
		} else {
			_specs_flush_run(s);
			_specs_close_span(s);
		}
	}
	if (f.bucket_id >= 0) {
		const ChunkBucket &cb = chunk_buckets[f.bucket_id];
		if (f.nearest != c_nearest || f.fill != c_fill || f.simple != c_simple || (int)cb.slices.size() >= (small_buckets ? BUCKET_MAX_CHUNKS_SMALL : BUCKET_MAX_CHUNKS) || f.count + len > BUCKET_MAX_OPS || !_bucket_takes(cb, c->box)) {
			_specs_flush_run(s);
			_specs_close_span(s);
		}
	}
	if (f.bucket_id < 0) {
		ChunkBucket cb;
		cb.layers_open = s.layers_open;
		cb.inside_rounded_clip = s.rounded_clips_open > 0;
		cb.clip_id = _specs_rounded_clip_id(s);
		cb.has_prior_ink = carried_prior_ink;
		cb.nearest = c_nearest;
		cb.fill = c_fill;
		cb.simple = c_simple;
		f.bucket_id = (int)chunk_buckets.size();
		chunk_buckets.push_back(cb);
	}
	BucketSlice slice(c->box, ref.item_idx, 0, (uint32_t)len);
	if (chunk_buckets[f.bucket_id].slices.is_empty() && !carried_prior_ink) {
		slice.alone = lone_chunks.has(c->box) || i + len >= s.n || chunk_ops[i + len].op_index != 0;
		if (!slice.alone) {
			const DisplayChunk *nc = chunk_ops[i + len].chunk;
			bool n_nearest = false, n_fill = false, n_simple = false;
			slice.alone = lone_chunks.has(nc->box) || !_chunk_slice_is_bucketable(nc, chunk_ops[i + len].item_idx, s.layers_open, n_nearest, n_fill, n_simple);
		}
		slice.whole = slice.alone && _draws_whole(c, 0, (uint32_t)len);
	}
	chunk_buckets[f.bucket_id].slices.push_back(slice);
	for (int k = 0; k < len; k++) {
		_specs_feed_draw_op(s, i + k, c_nearest, c_fill, c_simple, 0, false, _specs_last_slice_whole(s));
	}
	i += len;
}

// A chunk whose ops are drawn in buckets: a cut one, one taken over, or a new one. False: it is not (bucketable).
bool CanvasPainter::_specs_chunk_bucket(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind) {
	if (!(ref.op_index == 0 && c && _chunk_slice_is_bucketable(c, ref.item_idx, s.layers_open, r_kind.nearest, r_kind.fill, r_kind.simple))) {
		return false;
	}
	const int len = (int)c->ops.size();
	if (_specs_cut_chunk(s, i, ref, c, r_kind, len) || _specs_take_old_bucket(s, i, ref, c, r_kind, len)) {
		return true;
	}
	_specs_open_bucket(s, i, ref, c, r_kind, len);
	return true;
}

// A chunk that is one layer around its ops: the ops are a bucket inside the layer.
bool CanvasPainter::_specs_wrapped_layer(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind) {
	bool &c_nearest = r_kind.nearest;
	bool &c_fill = r_kind.fill;
	bool &c_simple = r_kind.simple;
	uint64_t wrapper_hash = 0;
	if (ref.op_index == 1 && c && _chunk_wrapped_layer_is_bucketable(c, s.layers_open, c_nearest, c_fill, c_simple, wrapper_hash)) {
		const uint32_t body_len = c->ops.size() - 2;
		SpecsFold::Frame &f = s.frames[s.frames.size() - 1];
		if (f.count > 0) {
			_specs_flush_run(s);
			_specs_close_span(s);
		}
		ChunkBucket cb;
		cb.layers_open = s.layers_open;
		cb.wrapped_layer = true;
		cb.wrapper_hash = wrapper_hash;
		cb.inside_rounded_clip = s.rounded_clips_open > 0;
		cb.clip_id = _specs_rounded_clip_id(s);
		cb.nearest = c_nearest;
		cb.fill = c_fill;
		cb.simple = c_simple;
		cb.slices.push_back(BucketSlice(c->box, 0, 1, c->ops.size() - 1));
		cb.slices[0].alone = true;
		cb.slices[0].whole = _draws_whole(c, 1, c->ops.size() - 1);
		f.bucket_id = (int)chunk_buckets.size();
		chunk_buckets.push_back(cb);
		for (uint32_t k = 0; k < body_len; k++) {
			_specs_feed_draw_op(s, i + (int)k, c_nearest, c_fill, c_simple, 0, false, _specs_last_slice_whole(s));
		}
		i += (int)body_len;
		return true;
	}
	return false;
}

// What a clipping box draws inside its clip: a bucket of its own, so that the clip can change in place.
bool CanvasPainter::_specs_clip_body(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind) {
	bool &c_nearest = r_kind.nearest;
	bool &c_fill = r_kind.fill;
	bool &c_simple = r_kind.simple;
	const int own_clip = s.frames[s.frames.size() - 1].clip_id;
	if (own_clip >= 0 && c && chunk_clips[own_clip].chunk == c->box && specs_op_of_clip_body(c, ref.op_index)) {
		// What it draws inside its clip: a bucket too.
		const uint32_t body_end = c->ops.size() - 1;
		const int len = (int)(body_end - ref.op_index);
		_ops_range_is_bucketable(c, ref.op_index, body_end, s.layers_open, c_nearest, c_fill, c_simple);
		ChunkBucket cb;
		cb.layers_open = s.layers_open;
		cb.part = ChunkBucket::PART_BODY;
		cb.inside_rounded_clip = s.rounded_clips_open > 0;
		cb.clip_id = own_clip;
		cb.nearest = c_nearest;
		cb.fill = c_fill;
		cb.simple = c_simple;
		cb.slices.push_back(BucketSlice(c->box, 0, ref.op_index, body_end));
		cb.slices[0].alone = true;
		cb.slices[0].whole = _draws_whole(c, ref.op_index, body_end);
		s.frames[s.frames.size() - 1].bucket_id = (int)chunk_buckets.size();
		chunk_clips[own_clip].body_bucket = (int)chunk_buckets.size();
		chunk_buckets.push_back(cb);
		for (int k = 0; k < len; k++) {
			_specs_feed_draw_op(s, i + k, c_nearest, c_fill, c_simple, 0, false, _specs_last_slice_whole(s));
		}
		i += len;
		return true;
	}
	return false;
}

// A clipping box that is a scissor: what it draws before the clip is a bucket, and the clip that follows can change in place.
bool CanvasPainter::_specs_clip_lead(SpecsFold &s, int &i, const ChunkOpRef &ref, const DisplayChunk *c, SpecsKind &r_kind) {
	bool &c_nearest = r_kind.nearest;
	bool &c_fill = r_kind.fill;
	bool &c_simple = r_kind.simple;
	if (ref.op_index == 0 && c && s.rounded_clips_open == 0 && s.pending_clip < 0) {
		const int lead = _clip_chunk_lead(c);
		const uint32_t body_begin = lead + 1, body_end = c->ops.size() - 1;
		bool b_nearest = false, b_fill = false, b_simple = false;
		if (lead >= 0 && (lead == 0 || _ops_range_is_bucketable(c, 0, lead, s.layers_open, c_nearest, c_fill, c_simple)) && (body_begin >= body_end || _ops_range_is_bucketable(c, body_begin, body_end, s.layers_open, b_nearest, b_fill, b_simple))) {
			const PaintOp &push = c->ops[lead];
			const bool rounded = push.shape.is_rounded();
			if (_clip_is_scissor(push, (square_clips[i + lead] & CLIP_SQUARE) != 0)) {
				ChunkClip clip;
				clip.chunk = c->box;
				clip.rounded = rounded;
				clip.layout = _clip_chunk_layout(c, lead);
				if (lead > 0) {
					_specs_flush_run(s);
					_specs_close_span(s);
					ChunkBucket cb;
					cb.layers_open = s.layers_open;
					cb.part = ChunkBucket::PART_LEAD;
					cb.nearest = c_nearest;
					cb.fill = c_fill;
					cb.simple = c_simple;
					cb.slices.push_back(BucketSlice(c->box, 0, 0, (uint32_t)lead));
					cb.slices[0].alone = true;
					cb.slices[0].whole = _draws_whole(c, 0, (uint32_t)lead);
					s.frames[s.frames.size() - 1].bucket_id = (int)chunk_buckets.size();
					chunk_buckets.push_back(cb);
					for (int k = 0; k < lead; k++) {
						_specs_feed_draw_op(s, i + k, c_nearest, c_fill, c_simple, 0, false, _specs_last_slice_whole(s));
					}
				}
				s.pending_clip = (int)chunk_clips.size();
				chunk_clips.push_back(clip);
				i += lead;
				return true; // with the PUSH_CLIP, below
			}
		}
	}
	return false;
}

// An op that is not drawn in a bucket: a group opens or closes, a backdrop filter, a shader image, or a draw op joins the run.
void CanvasPainter::_specs_plain_op(SpecsFold &s, int i, const DisplayList &p_list) {
	if (s.frames[s.frames.size() - 1].bucket_id >= 0) {
		_specs_flush_run(s);
		_specs_close_span(s);
	}
	_select_tables(i);
	const PaintOp &op = _op_at(i);
	switch (op.type) {
		case PAINT_SLOT:
			break;
		case PAINT_PUSH_CLIP:
		case PAINT_PUSH_LAYER: {
			_specs_flush_run(s);
			_specs_close_span(s);
			Spec group;
			group.kind = op.type == PAINT_PUSH_CLIP ? Node::CLIP : (op.x().viewport_index >= 0 ? Node::VIEWPORT : Node::LAYER);
			group.key = hmix(_hash_op(op), (uint64_t)group.kind);
			if (op.type == PAINT_PUSH_CLIP && (square_clips[i] & CLIP_SQUARE)) {
				group.square = true;
				group.key = hmix(group.key, 0x5C1A5ULL);
			}
			if (op.type == PAINT_PUSH_CLIP && _clip_is_scissor(op, group.square)) {
				group.loose = hmix(hmix(0x5C155D0ULL, (uint64_t)group.kind), group.square ? 0x5C1A5ULL : 0);
				group.params = hbytes(0x5C155ULL, &op.shape.rect, sizeof(Rect2));
			}
			if (op.type == PAINT_PUSH_LAYER) {
				group.params = _layer_params(op);
				if (op.x().viewport_index < 0 && op.x().filter_index < 0 && op.x().mask_index < 0 && op.resource_index < 0 && chunk_ops[i].op_index == 0 && chunk_ops[i].chunk_id < p_list.chunks.size()) {
					ChunkLayer cl;
					cl.chunk = chunk_ops[i].chunk_id;
					cl.keeps_pixels = _layer_keeps_pixels(op);
					group.layer_id = (int)chunk_layers.size();
					chunk_layers.push_back(cl);
				}
				if (op.x().viewport_index >= 0 && op.x().viewport_index < _viewports().size()) {
					group.extra = _viewport_hash(_viewports()[op.x().viewport_index]);
				} else if (op.x().filter_index >= 0 && op.x().filter_index < _filters().size()) {
					group.extra = _filters()[op.x().filter_index].hash;
				} else if (op.x().mask_index >= 0 && op.x().mask_index < _masks().size()) {
					group.extra = _masks()[op.x().mask_index].hash;
				} else if (op.resource_index >= 0 && op.resource_index < _materials().size()) {
					group.extra = _materials()[op.resource_index].params_hash;
				}
			}
			group.op_begin = i;
			group.op_end = i + 1;
			SpecsFold::Frame nf;
			if (s.pending_clip >= 0) {
				group.clip_id = s.pending_clip;
				nf.clip_id = s.pending_clip;
				s.pending_clip = -1;
			}
			nf.spec = _add_spec(s.frames[s.frames.size() - 1].spec, group);
			nf.is_layer = op.type == PAINT_PUSH_LAYER && !_layer_keeps_pixels(op);
			nf.is_rounded_clip = op.type == PAINT_PUSH_CLIP && op.shape.is_rounded() && !op.force_mask && op.x().polygon_index < 0;
			s.layers_open += nf.is_layer ? 1 : 0;
			s.rounded_clips_open += nf.is_rounded_clip ? 1 : 0;
			s.frames.push_back(nf);
		} break;
		case PAINT_BACKDROP_FILTER: {
			_specs_flush_run(s);
			_specs_close_span(s);
			Spec backdrop;
			backdrop.kind = Node::BACKDROP;
			backdrop.key = hmix(_hash_op(op), (uint64_t)backdrop.kind);
			backdrop.extra = op.x().filter_index >= 0 && op.x().filter_index < _filters().size() ? _filters()[op.x().filter_index].hash : 0;
			backdrop.content = hmix(backdrop.key, backdrop.extra);
			backdrop.op_begin = i;
			backdrop.op_end = i + 1;
			SpecsFold::Frame &f = s.frames[s.frames.size() - 1];
			_add_spec(f.spec, backdrop);
			f.acc = hmix(f.acc, backdrop.content);
		} break;
		case PAINT_SHADER_IMAGE: {
			_specs_flush_run(s);
			_specs_close_span(s);
			Spec shader;
			shader.kind = Node::SHADER;
			shader.key = hmix(_hash_op(op), (uint64_t)shader.kind);
			shader.extra = op.resource_index >= 0 && op.resource_index < _materials().size() ? _materials()[op.resource_index].params_hash : 0;
			shader.content = hmix(shader.key, shader.extra);
			shader.op_begin = i;
			shader.op_end = i + 1;
			SpecsFold::Frame &f = s.frames[s.frames.size() - 1];
			_add_spec(f.spec, shader);
			f.acc = hmix(f.acc, shader.content);
		} break;
		case PAINT_POP_CLIP:
		case PAINT_POP_LAYER:
			if (s.frames.size() > 1) {
				_specs_close_group(s);
			}
			break;
		default: {
			SpecsFold::Frame &f = s.frames[s.frames.size() - 1];
			const bool nearest = op.type == PAINT_IMAGE && op.nearest;
			const bool fill = s.layers_open == 0 && _fill_eligible(op);
			const bool simple = !fill && _simple_eligible(op);
			const uint32_t hot_op = op_hot[i];
			if (f.count > 0 && (f.nearest != nearest || f.fill != fill || f.simple != simple || hot_op != f.hot)) {
				_specs_flush_run(s);
			}
			if (f.count == 0 && s.run_ink.size() > SPECS_SPAN_INK_MAX) {
				_specs_close_span(s);
			}
			_specs_feed_draw_op(s, i, nearest, fill, simple, hot_op, true, false);
		} break;
	}
}

void CanvasPainter::_build_specs_chunks(const LayoutTree &p_tree, const DisplayList &p_list) {
	tree = &p_tree;
	list = &p_list;
	using_chunk_ops = true;
	active_tables = nullptr;
	chunk_ops.clear();
	// What the buckets on the canvas show is still good where no chunk of a bucket changed: those are taken over as they are.
	old_buckets.clear();
	old_unchanged.clear();
	buckets_reused = 0;
	if (chunk_map_valid && buckets_scale == render_scale && buckets_small == small_buckets) {
		SWAP(old_buckets, chunk_buckets);
		old_unchanged.resize(old_buckets.size());
		for (uint32_t k = 0; k < old_buckets.size(); k++) {
			const ChunkBucket &b = old_buckets[k];
			bool same = b.valid && b.run_node && b.part == ChunkBucket::PART_CHUNK && !b.wrapped_layer && !b.inside_rounded_clip && !b.has_prior_ink && (!b.has_interiors || b.interior_node);
			for (uint32_t i = 0; same && i < b.slices.size(); i++) {
				const BucketSlice &s = b.slices[i];
				same = s.drawn != 0 && s.chunk < p_list.chunks.size() && _chunk(p_list, s.chunk) && _chunk(p_list, s.chunk)->version == s.drawn;
			}
			old_unchanged[k] = same ? 1 : 0;
		}
	}
	buckets_scale = render_scale;
	buckets_small = small_buckets;
	chunk_buckets.clear();
	chunk_clips.clear();
	chunk_layers.clear();
	if (p_list.total_ops > 0) {
		chunk_ops.reserve(p_list.total_ops);
	}
	_clear_elided();
	elided_clips = 0;
	if (!p_list.chunks.is_empty() && p_list.chunks[0]) {
		_walk_chunk(p_list, p_list.chunks[0], chunk_ops);
	}
	_find_square_clips();
	// Clips that cut nothing are left out of their chunks (their PUSH_CLIP and POP_CLIP), so runs and buckets go across them.
	if (_note_idle_clips()) {
		_check_clips(p_list, 0, nullptr, false, true);
		chunk_ops.clear();
		_walk_chunk(p_list, _chunk(p_list, 0), chunk_ops);
		_find_square_clips();
	}

	SpecsFold s;
	s.n = (int)chunk_ops.size();
	hot_runs = 0;
	_track_ops();
	hoisted.resize(s.n);
	for (int i = 0; i < s.n; i++) {
		hoisted[i] = 0;
	}

	specs.clear();
	Spec root_spec;
	root_spec.kind = Node::ROOT;
	specs.push_back(root_spec);
	s.frames.push_back(SpecsFold::Frame());

	for (int i = 0; i < s.n;) {
		const ChunkOpRef &ref = chunk_ops[i];
		const DisplayChunk *c = ref.chunk;
		SpecsKind kind;
		if (_specs_chunk_bucket(s, i, ref, c, kind) || _specs_wrapped_layer(s, i, ref, c, kind) || _specs_clip_body(s, i, ref, c, kind) || _specs_clip_lead(s, i, ref, c, kind)) {
			continue;
		}
		_specs_plain_op(s, i, p_list);
		i++;
	}
	while (s.frames.size() > 1) {
		_specs_close_group(s);
	}
	_specs_flush_run(s);
	_specs_close_span(s);
	SpecsFold::Frame &top = s.frames[0];
	specs[0].content = hmix(top.acc, 0x2007);
	old_buckets.clear();
	old_unchanged.clear();
	active_tables = nullptr;
}

void CanvasPainter::_invalidate_ancestors_and_viewports(Node *p_parent) {
	RenderingServer *rs = RenderingServer::get_singleton();
	for (Node *a = p_parent; a != nullptr; a = a->parent) {
		a->content = 0;
		if (a->kind == Node::VIEWPORT) {
			a->kids = 0;
			if (rs && a->viewport.is_valid() && a->vp_static) {
				rs->viewport_set_update_mode(a->viewport, RSE::VIEWPORT_UPDATE_ONCE);
				stats.viewport_renders_armed++;
			}
		}
	}
}

uint64_t CanvasPainter::_hash_chunk_own_ops(const DisplayChunk *p_c, bool p_layer_params, uint64_t *r_with_params, int *r_layers) const {
	if (!p_c || !p_c->mounted || p_c->items.size() > 1024) {
		if (r_with_params) {
			*r_with_params = 0;
		}
		if (r_layers) {
			*r_layers = 0;
		}
		return 0;
	}
	const ChunkTables *saved_tables = active_tables;
	active_tables = p_c->tables;
	uint64_t h = hmix(hmix(0xB0C4E701ULL, p_c->ops.size()), ((uint64_t)p_c->items.size() << 32) | p_c->child_chunk_count);
	for (uint32_t i = 0; i < p_c->items.size(); i++) {
		const ChunkItem &it = p_c->items[i];
		if (it.kind == ChunkItem::CHILD) {
			h = hmix(h, (uint64_t)it.kind << 60); // Which child it is: DisplayList::structure_changed and swapped_chunks.
			continue;
		}
		h = hmix(h, ((uint64_t)it.kind << 60) | ((uint64_t)it.begin << 30) | it.end);
	}
	uint64_t h2 = h; // the same with the layers' parameters (the walk of a second hash is not made: they differ only at the layers)
	int layers = 0;
	for (uint32_t i = 0; i < p_c->ops.size(); i++) {
		const PaintOp &op = p_c->ops[i];
		const uint64_t o = _hash_op(op);
		h = hmix(h, o);
		h2 = hmix(h2, o);
		if (op.type == PAINT_PUSH_LAYER) {
			layers++;
			if (p_layer_params) {
				h = hmix(h, _layer_params(op));
			}
			if (r_with_params) {
				h2 = hmix(h2, _layer_params(op));
			}
			uint64_t extra = 0;
			bool has_extra = true;
			if (op.x().viewport_index >= 0 && op.x().viewport_index < _viewports().size()) {
				extra = _viewport_hash(_viewports()[op.x().viewport_index]);
			} else if (op.x().filter_index >= 0 && op.x().filter_index < _filters().size()) {
				extra = _filters()[op.x().filter_index].hash;
			} else if (op.x().mask_index >= 0 && op.x().mask_index < _masks().size()) {
				extra = _masks()[op.x().mask_index].hash;
			} else if (op.resource_index >= 0 && op.resource_index < _materials().size()) {
				extra = _materials()[op.resource_index].params_hash;
			} else {
				has_extra = false;
			}
			if (has_extra) {
				h = hmix(h, extra);
				h2 = hmix(h2, extra);
			}
		} else if (op.type == PAINT_BACKDROP_FILTER) {
			if (op.x().filter_index >= 0 && op.x().filter_index < _filters().size()) {
				h = hmix(h, _filters()[op.x().filter_index].hash);
				h2 = hmix(h2, _filters()[op.x().filter_index].hash);
			}
		} else if (op.type == PAINT_SHADER_IMAGE) {
			if (op.resource_index >= 0 && op.resource_index < _materials().size()) {
				h = hmix(h, _materials()[op.resource_index].params_hash);
				h2 = hmix(h2, _materials()[op.resource_index].params_hash);
			}
		}
	}
	active_tables = saved_tables;
	if (r_with_params) {
		*r_with_params = h2 ? h2 : 1;
	}
	if (r_layers) {
		*r_layers = layers;
	}
	return h ? h : 1;
}

void CanvasPainter::_rebuild_chunk_to_bucket(const DisplayList &p_list) {
	const uint32_t box_count = p_list.chunks.size();
	chunk_to_bucket.resize(box_count);
	chunk_to_clip.resize(box_count);
	non_bucket_chunk_hash.resize(box_count);
	for (uint32_t i = 0; i < box_count; i++) {
		chunk_to_bucket[i] = -1;
		chunk_to_clip[i] = -1;
		non_bucket_chunk_hash[i] = 0;
	}
	for (uint32_t k = 0; k < chunk_clips.size(); k++) {
		const ChunkClip &clip = chunk_clips[k];
		if (clip.node && clip.chunk < box_count) {
			chunk_to_clip[clip.chunk] = (int32_t)k;
		}
	}
	chunk_to_layer.resize(box_count);
	for (uint32_t i = 0; i < box_count; i++) {
		chunk_to_layer[i] = -1;
	}
	for (uint32_t k = 0; k < chunk_layers.size(); k++) {
		ChunkLayer &cl = chunk_layers[k];
		if (cl.node && cl.chunk < box_count && p_list.chunks[cl.chunk]) {
			cl.shape = _hash_chunk_own_ops(_chunk(p_list, cl.chunk), false);
			chunk_to_layer[cl.chunk] = (int32_t)k;
		}
	}
	for (uint32_t bid = 0; bid < chunk_buckets.size(); bid++) {
		const ChunkBucket &b = chunk_buckets[bid];
		if (!b.valid || !b.run_node) {
			continue;
		}
		if (b.part == ChunkBucket::PART_BODY) {
			continue; // found through the clip it is in (ChunkClip::body_bucket)
		}
		for (const BucketSlice &s : b.slices) {
			if (s.chunk < box_count) {
				chunk_to_bucket[s.chunk] = b.part == ChunkBucket::PART_PIECE ? (int32_t)b.piece_first : (int32_t)bid;
			}
		}
	}
	for (uint32_t cid = 0; cid < box_count; cid++) {
		if ((chunk_to_bucket[cid] < 0 || chunk_to_clip[cid] >= 0) && p_list.chunks[cid]) {
			non_bucket_chunk_hash[cid] = _hash_chunk_own_ops(_chunk(p_list, cid));
		}
	}
}

// The clip of a clipping box, or what is inside a rounded one, changed: gives the clip its new rectangle. False when it has to be made again:
// the box is not laid out as it was, or a rounded clip now needs its mask (something inside reaches a corner).
bool CanvasPainter::_update_chunk_clip(ChunkClip &r_clip, const DisplayList &p_list) {
	const DisplayChunk *c = _chunk(p_list, r_clip.chunk);
	const int lead = _clip_chunk_lead(c);
	if (lead < 0 || !r_clip.node || _clip_chunk_layout(c, lead) != r_clip.layout) {
		return false;
	}
	if (r_clip.rounded) {
		chunk_ops.clear();
		using_chunk_ops = true;
		_walk_chunk(p_list, c, chunk_ops);
		for (uint32_t i = lead + 1; i < chunk_ops.size(); i++) {
			const PaintOp &op = chunk_ops[i].chunk->ops[chunk_ops[i].op_index];
			if (op.type == PAINT_PUSH_CLIP && op.shape.is_rounded()) {
				return false; // a rounded clip in this one has corners of its own
			}
		}
		_find_square_clips();
		if (!(square_clips[lead] & CLIP_SQUARE)) {
			return false;
		}
	}
	active_tables = c->tables;
	const PaintOp &push = c->ops[lead];
	const uint64_t params = hbytes(0x5C155ULL, &push.shape.rect, sizeof(Rect2));
	uint64_t key = hmix(_hash_op(push), (uint64_t)Node::CLIP);
	if (r_clip.rounded) {
		key = hmix(key, 0x5C1A5ULL);
	}
	if (key != r_clip.node->key) {
		if (params != r_clip.node->params) {
			_apply_clip(r_clip.node, push);
			r_clip.node->params = params;
		}
		r_clip.node->key = key;
		_invalidate_ancestors_and_viewports(r_clip.node);
	}
	return true;
}

bool CanvasPainter::_update_chunk_bucket(ChunkBucket &r_bucket, const DisplayList &p_list, bool p_clip_checked) {
	if (!r_bucket.valid || !r_bucket.run_node || r_bucket.has_prior_ink || (r_bucket.has_interiors && !r_bucket.interior_node)) {
		return false;
	}
	chunk_ops.clear();
	if (r_bucket.facts_scale != render_scale) {
		r_bucket.facts_scale = render_scale;
		for (BucketSlice &s : r_bucket.slices) {
			s.version = 0;
		}
	}
	bool has_draw = false;
	bool nearest = false;
	bool fill = false;
	bool simple = false;
	bool text_still = false; // a chunk changed, and a text of it did not
	using_chunk_ops = true;
	for (BucketSlice &s : r_bucket.slices) {
		if (s.chunk >= p_list.chunks.size() || !p_list.chunks[s.chunk]) {
			return false;
		}
		const DisplayChunk *c = _chunk(p_list, s.chunk);
		uint32_t op_begin = r_bucket.wrapped_layer ? 1 : 0;
		uint32_t op_end = c->ops.size() - op_begin;
		if (r_bucket.part == ChunkBucket::PART_PIECE) {
			if (c->ops.size() != r_bucket.piece_ops || c->items.size() != c->child_chunk_count + 1 || s.item_idx >= c->items.size()) {
				return false;
			}
			const ChunkItem &it = c->items[s.item_idx];
			if (it.kind != ChunkItem::OPS || it.begin != 0 || it.end != c->ops.size()) {
				return false;
			}
			op_begin = s.op_begin;
			op_end = s.op_end;
		} else if (r_bucket.part != ChunkBucket::PART_CHUNK) {
			const int lead = _clip_chunk_lead(c);
			if (lead < 0) {
				return false;
			}
			op_begin = r_bucket.part == ChunkBucket::PART_LEAD ? 0 : lead + 1;
			op_end = r_bucket.part == ChunkBucket::PART_LEAD ? lead : c->ops.size() - 1;
		}
		const bool known = s.version != 0 && s.version == c->version && s.facts.size() == op_end - op_begin;
		if (!known) {
			s.version = 0;
			if (r_bucket.part != ChunkBucket::PART_CHUNK) {
				if (!_ops_range_is_bucketable(c, op_begin, op_end, r_bucket.layers_open, s.nearest, s.fill, s.simple)) {
					return false;
				}
			} else if (r_bucket.wrapped_layer) {
				uint64_t wh = 0;
				if (!_chunk_wrapped_layer_is_bucketable(c, r_bucket.layers_open, s.nearest, s.fill, s.simple, wh) || wh != r_bucket.wrapper_hash) {
					return false;
				}
			} else if (!_chunk_slice_is_bucketable(c, s.item_idx, r_bucket.layers_open, s.nearest, s.fill, s.simple)) {
				return false;
			}
		}
		if (!has_draw) {
			nearest = s.nearest;
			fill = s.fill;
			simple = s.simple;
			has_draw = true;
		} else if (s.nearest != nearest || s.fill != fill || s.simple != simple) {
			return false;
		}
		for (uint32_t k = op_begin; k < op_end; k++) {
			chunk_ops.push_back({ c, k, s.chunk, s.item_idx });
		}
		if (!known) {
			if (s.alone && _draws_whole(c, op_begin, op_end) != s.whole) {
				return false; // grew or shrank past what is worth drawing apart: grouped again
			}
			bool keep = true;
			const bool had_facts = s.facts.size() == op_end - op_begin;
			s.facts.resize(op_end - op_begin);
			const int first = (int)chunk_ops.size() - (int)(op_end - op_begin);
			for (uint32_t k = 0; k < op_end - op_begin; k++) {
				_select_tables(first + (int)k);
				const PaintOp &op = _op_at(first + (int)k);
				OpFacts &f = s.facts[k];
				const uint64_t hash_before = f.hash;
				f = OpFacts();
				f.hash = _hash_op(op);
				text_still = text_still || (had_facts && op.type == PAINT_TEXT && f.hash == hash_before);
				f.command = !fill && (op.type == PAINT_BOX || op.type == PAINT_OUTLINE || op.type == PAINT_FOCUS_RING || op.type == PAINT_SHADOW);
				f.splits = !fill && r_bucket.layers_open == 0 && _box_interior(op, f.interior);
				f.has_interior = f.splits && !s.whole;
				f.bounded = op.type == PAINT_PUSH_CLIP || op.type == PAINT_POP_CLIP || _ink_bounds(op, f.ink); // (an empty clip pair draws nothing: as in feed_draw_op)
				f.commands = f.command ? _hash_op_commands(op, f.hash, nullptr) : f.hash;
				// A hash that takes in something besides the chunk (a StyleBox that changed under the page) is worked out every time.
				keep = keep && op.paint_hash != 0;
			}
			s.version = keep ? c->version : 0;
		}
	}
	if (!has_draw || (int)chunk_ops.size() > BUCKET_MAX_OPS) {
		return false;
	}
	const bool eff_simple = simple && !fill;
	if (nearest != r_bucket.nearest || fill != r_bucket.fill || eff_simple != r_bucket.simple) {
		return false; // shader/batch kind changed: reconcile to keep bucket boundaries identical to a fresh replay
	}
	const int n = (int)chunk_ops.size();
	hoisted.resize(n);

	LocalVector<Rect2> run_ink;
	run_ink.reserve(n * 4);
	bool run_unbounded = false;
	bool run_hoists = false;
	uint64_t run_hoist_key = 0;
	uint64_t key = 0;
	uint64_t rows_key = 0;
	int at = 0;
	for (const BucketSlice &s : r_bucket.slices) {
		for (const OpFacts &f : s.facts) {
			const int i = at++;
			hoisted[i] = 0;
			bool hoist = f.has_interior && !run_unbounded && _drawn_apart(f.interior);
			for (uint32_t k = 0; hoist && k < run_ink.size(); k++) {
				hoist = !run_ink[k].intersects(f.interior);
			}
			uint64_t cmd_h = f.commands;
			if (hoist) {
				_select_tables(i);
				const PaintOp &op = _op_at(i);
				hoisted[i] = 1;
				run_hoists = true;
				cmd_h = hbytes(hbytes(hfloat(hmix(0x401C0DEULL, (uint64_t)op.type), render_scale), &f.interior, sizeof(Rect2)), &op.color, sizeof(Color));
				run_hoist_key = hmix(run_hoist_key, cmd_h);
				Rect2 strips[4];
				const int ns = _ring_strips(snap_box_rect(op.shape.rect).grow(1.0f), f.interior, strips);
				for (int k = 0; k < ns; k++) {
					run_ink.push_back(strips[k]);
				}
				if (f.command) {
					cmd_h = _hash_op_commands(op, f.hash, &f.interior);
				}
			} else {
				if (f.splits) {
					_select_tables(i);
					cmd_h = hmix(_hash_op_commands(_op_at(i), f.hash, &f.interior), SPLIT_IN_PLACE);
				}
				if (!f.bounded) {
					run_unbounded = true;
				} else if (f.ink.size.x > 0.0f && f.ink.size.y > 0.0f) {
					run_ink.push_back(f.ink);
				}
			}
			if (f.command) {
				rows_key = hmix(rows_key, f.hash);
			}
			key = hmix(key, cmd_h);
		}
	}
	if (run_hoists != r_bucket.has_interiors) {
		return false; // interior companion node must be added or removed via reconcile
	}

	const uint64_t run_key = hmix(key, nearest ? (eff_simple ? 0xA11D2 : 0xA11CF) : (fill ? 0xA11D0 : (eff_simple ? 0xA11D1 : 0xA11CE)));
	const uint64_t hoist_key = run_hoists ? hmix(0xA11D9ULL, run_hoist_key) : 0;

	const bool run_cmds_same = (run_key == r_bucket.run_node->key);
	if (run_hoists) {
		r_bucket.hoists.resize(n);
		for (int i = 0; i < n; i++) {
			r_bucket.hoists[i] = hoisted[i];
		}
	}
	if (r_bucket.inside_rounded_clip && !run_cmds_same && !p_clip_checked) {
		return false; // geometry changed inside a rounded clip: re-run _find_square_clips()
	}

	Spec run_spec;
	run_spec.kind = Node::RUN;
	run_spec.key = run_key;
	run_spec.rows = rows_key;
	run_spec.content = hmix(run_key, rows_key);
	run_spec.nearest = nearest;
	run_spec.fill = fill;
	run_spec.simple = eff_simple;
	run_spec.in_layer = r_bucket.layers_open > 0;
	run_spec.op_begin = 0;
	run_spec.op_end = n;

	bool changed = false;
	if (r_bucket.wrapped_layer) {
		// An element that fades or moves: the same layer with another opacity or transform.
		const DisplayChunk *c = _chunk(p_list, r_bucket.slices[0].chunk);
		Node *layer = r_bucket.parent;
		active_tables = c->tables;
		const PaintOp &push = c->ops[0];
		const uint64_t params = _layer_params(push);
		if (layer->params != params) {
			if (layer->kind != Node::LAYER) {
				return false;
			}
			_apply_layer(layer, push);
			changed = true;
		}
	}
	if (run_hoists && hoist_key != r_bucket.interior_node->key) {
		Spec inner_spec;
		inner_spec.kind = Node::RUN;
		inner_spec.fill = true;
		inner_spec.interiors = true;
		inner_spec.key = hoist_key;
		inner_spec.content = hoist_key;
		inner_spec.op_begin = 0;
		inner_spec.op_end = n;
		_recycle_run(r_bucket.interior_node, inner_spec);
		changed = true;
	}
	if (run_cmds_same) {
		if (rows_key != r_bucket.run_node->rows) {
			if (!_rewrite_rows(r_bucket.run_node, run_spec)) {
				_recycle_run(r_bucket.run_node, run_spec);
				if (alloc_failed) {
					return false;
				}
			}
			r_bucket.run_node->content = run_spec.content;
			changed = true;
		} else if (!changed) {
			stats.kept++;
		}
	} else {
		_note_lone_change(r_bucket, p_list, text_still);
		_recycle_run(r_bucket.run_node, run_spec);
		if (alloc_failed) {
			return false;
		}
		r_bucket.fill = fill;
		r_bucket.simple = eff_simple;
		r_bucket.nearest = nearest;
		changed = true;
	}
	if (changed) {
		_invalidate_ancestors_and_viewports(r_bucket.parent);
	}
	for (BucketSlice &s : r_bucket.slices) {
		s.drawn = s.version;
	}
	return true;
}

// Where the pieces of a chunk start: at each text (the lines of one text stay together), what is drawn before the first text with it. Texts
// share a piece when there are more than PIECES_MAX.
void CanvasPainter::_cut_chunk(const DisplayChunk *p_chunk, LocalVector<uint32_t> &r_starts) const {
	LocalVector<uint32_t> texts;
	BoxId last = INVALID_BOX;
	for (uint32_t i = 0; i < p_chunk->ops.size(); i++) {
		const PaintOp &op = p_chunk->ops[i];
		if (op.type == PAINT_TEXT && op.box != last) {
			texts.push_back(i);
			last = op.box;
		}
	}
	const uint32_t step = (texts.size() + PIECES_MAX - 1) / PIECES_MAX;
	r_starts.push_back(0);
	for (uint32_t i = MAX(step, 1u); i < texts.size(); i += step) {
		r_starts.push_back(texts[i]);
	}
}

// The bucket is about to be recorded again whole: was it for some of its slices only, with text standing still in another?
void CanvasPainter::_note_lone_change(ChunkBucket &r_bucket, const DisplayList &p_list, bool p_text_still) {
	if (r_bucket.lone_changes >= LONE_CHANGES_MIN || r_bucket.part != ChunkBucket::PART_CHUNK || r_bucket.wrapped_layer) {
		return;
	}
	if (r_bucket.slices.size() == 1) {
		if (p_text_still && cut_chunks.size() < LONE_CHUNKS_MAX && ++r_bucket.lone_changes >= LONE_CHANGES_MIN) {
			cut_chunks.insert(r_bucket.slices[0].chunk);
			regroup_lone = true;
		}
		return;
	}
	if (lone_chunks.size() >= LONE_CHUNKS_MAX) {
		return;
	}
	bool still_text = p_text_still;
	for (const BucketSlice &s : r_bucket.slices) {
		if (s.drawn == 0) {
			return; // cannot be told
		}
		if (s.drawn == s.version && !still_text) {
			for (const PaintOp &op : _chunk(p_list, s.chunk)->ops) {
				still_text = still_text || op.type == PAINT_TEXT;
			}
		}
	}
	if (!still_text || ++r_bucket.lone_changes < LONE_CHANGES_MIN) {
		return;
	}
	for (const BucketSlice &s : r_bucket.slices) {
		if (s.drawn != s.version) {
			lone_chunks.insert(s.chunk);
		}
	}
	regroup_lone = true;
}

bool CanvasPainter::has_split_items() const {
	return small_buckets || !lone_chunks.is_empty() || !cut_chunks.is_empty() || hot_runs > 0;
}

void CanvasPainter::rejoin() {
	lone_chunks.clear();
	cut_chunks.clear();
	replay_serial += HOT_QUIET + 1; // no op is hot
	small_buckets = false;
	structure_churn = STRUCTURE_CHURN_MAX / 2; // as a new page: small again if it goes on changing
	rejoin_due = true;
}

// Notes what kind of change this list is. True when the buckets are worth making again in the other size.
bool CanvasPainter::_choose_bucket_size(const DisplayList &p_list) {
	structure_churn = p_list.structure_changed ? MIN(structure_churn + STRUCTURE_CHURN_MAX / 8, STRUCTURE_CHURN_MAX) : MAX(structure_churn - 1, 0);
	const bool small = small_buckets ? structure_churn < STRUCTURE_CHURN_MAX / 2 : structure_churn == 0;
	if (small == small_buckets) {
		return false;
	}
	small_buckets = small;
	return true;
}

// A chunk took another's place: its slice of the bucket is the new one's, which _update_chunk_bucket() then draws (or finds it does not fit).
bool CanvasPainter::_swap_chunk(BoxId p_gone, BoxId p_came, const DisplayList &p_list) {
	if (p_gone >= chunk_to_bucket.size() || p_came >= p_list.chunks.size() || !p_list.chunks[p_came] || chunk_to_bucket[p_gone] < 0 || chunk_to_clip[p_gone] >= 0 || (p_gone < chunk_to_layer.size() && chunk_to_layer[p_gone] >= 0)) {
		return false;
	}
	const int32_t bid = chunk_to_bucket[p_gone];
	ChunkBucket &b = chunk_buckets[bid];
	if (b.part != ChunkBucket::PART_CHUNK) {
		return false;
	}
	const DisplayChunk *c = _chunk(p_list, p_came);
	const uint32_t edge = b.wrapped_layer ? 1 : 0;
	if (c->ops.size() <= edge * 2) {
		return false;
	}
	for (BucketSlice &s : b.slices) {
		if (s.chunk != p_gone) {
			continue;
		}
		const bool alone = s.alone;
		s = BucketSlice(p_came, 0, edge, (uint32_t)c->ops.size() - edge);
		s.alone = alone;
		s.whole = alone && _draws_whole(c, s.op_begin, s.op_end);
		chunk_to_bucket[p_gone] = -1;
		non_bucket_chunk_hash[p_gone] = 0;
		chunk_to_bucket[p_came] = bid;
		// What was learned of the place holds for what is in it now.
		if (lone_chunks.erase(p_gone)) {
			lone_chunks.insert(p_came);
		}
		return true;
	}
	return false;
}

// A chunk that is a plain layer (an element that moves, scales, rotates or fades) whose own ops changed only in the layer's transform and
// opacity: the layer's item takes them in place. False when anything else about the chunk differs (the caller records the page again).
bool CanvasPainter::_patch_chunk_layer(BoxId p_chunk, const DisplayList &p_list) {
	const ChunkLayer &cl = chunk_layers[chunk_to_layer[p_chunk]];
	const DisplayChunk *c = _chunk(p_list, p_chunk);
	if (!cl.node || cl.node->kind != Node::LAYER || !c || !c->mounted || c->ops.is_empty() || c->ops[0].type != PAINT_PUSH_LAYER) {
		return false;
	}
	const PaintOp &push = c->ops[0];
	if (push.x().viewport_index >= 0 || push.x().filter_index >= 0 || push.x().mask_index >= 0 || push.resource_index >= 0) {
		return false;
	}
	// One walk of the chunk's ops: the layers in it, and the hash with the layers' parameters and without them.
	uint64_t with_params = 0;
	int layers = 0;
	const uint64_t shape = _hash_chunk_own_ops(c, false, &with_params, &layers);
	if (layers != 1) {
		return false;
	}
	if (shape != cl.shape) {
		return false; // something else changed
	}
	const ChunkTables *saved_tables = active_tables;
	active_tables = c->tables;
	const bool same_kind = _layer_keeps_pixels(push) == cl.keeps_pixels; // what is below it was recorded for a layer that keeps (or moves) its pixels
	if (same_kind) {
		const uint64_t params = _layer_params(push);
		if (cl.node->params != params) {
			_apply_layer(cl.node, push);
			_invalidate_ancestors_and_viewports(cl.node);
		}
		non_bucket_chunk_hash[p_chunk] = with_params;
	}
	active_tables = saved_tables;
	return same_kind;
}

PaintReplayReason CanvasPainter::_try_replay_changed_chunks(const LayoutTree &p_tree, const DisplayList &p_list) {
	tree = &p_tree;
	list = &p_list;
	LocalVector<int32_t> dirty_buckets;
	HashSet<int32_t> seen_buckets; // used when there are many
	LocalVector<int32_t> few_buckets;
	auto first_time = [&](int32_t p_bucket) {
		if (few_buckets.size() < 16) {
			if (few_buckets.has(p_bucket)) {
				return false;
			}
			few_buckets.push_back(p_bucket);
			if (few_buckets.size() == 16) {
				for (int32_t b : few_buckets) {
					seen_buckets.insert(b);
				}
			}
			return true;
		}
		if (seen_buckets.has(p_bucket)) {
			return false;
		}
		seen_buckets.insert(p_bucket);
		return true;
	};
	LocalVector<int32_t> dirty_clips; // few: searched
	int layers_patched = 0;
	if (p_list.chunks.size() > chunk_to_bucket.size()) {
		// Boxes the tree got since the map was made.
		const uint32_t had = chunk_to_bucket.size();
		chunk_to_bucket.resize(p_list.chunks.size());
		chunk_to_clip.resize(p_list.chunks.size());
		chunk_to_layer.resize(p_list.chunks.size());
		non_bucket_chunk_hash.resize(p_list.chunks.size());
		for (uint32_t i = had; i < p_list.chunks.size(); i++) {
			chunk_to_bucket[i] = -1;
			chunk_to_clip[i] = -1;
			chunk_to_layer[i] = -1;
			non_bucket_chunk_hash[i] = 0;
		}
	}
	for (const DisplayList::SwappedChunk &swap : p_list.swapped_chunks) {
		// A chunk with a clip of its own left out is not swapped; the chunk that takes another's place answers to the same clips.
		if (elided_chunks.has(swap.gone)) {
			return PAINT_REPLAY_SWAP_FAILED;
		}
		const ClipHold *gone_hold = clip_holds.getptr(swap.gone);
		if (gone_hold) {
			const ClipHold hold = *gone_hold;
			clip_holds.insert(swap.came, hold);
			if (!_check_clips(p_list, swap.came, &hold, true, false)) {
				return PAINT_REPLAY_CLIP_NOT_UPDATABLE;
			}
		}
		if (!_swap_chunk(swap.gone, swap.came, p_list)) {
			return PAINT_REPLAY_SWAP_FAILED;
		}
	}
	if (!_idle_clips_still_hold(p_list)) {
		return PAINT_REPLAY_CLIP_NOT_UPDATABLE;
	}
	for (BoxId cid : p_list.changed_chunks) {
		if (cid >= chunk_to_bucket.size()) {
			return PAINT_REPLAY_CHUNK_UNMAPPED;
		}
		const int32_t bid = chunk_to_bucket[cid];
		const int32_t own_clip = chunk_to_clip[cid];
		// A clipping box is in the list too when only something inside it changed: what it draws itself is left alone then.
		uint64_t own_ops = 0;
		if (own_clip >= 0) {
			own_ops = cid < p_list.chunks.size() ? _hash_chunk_own_ops(_chunk(p_list, cid)) : 0;
			if (own_ops != 0 && own_ops == non_bucket_chunk_hash[cid] && !chunk_clips[own_clip].rounded) {
				continue;
			}
		}
		const int32_t clip_id = own_clip >= 0 ? own_clip : (bid >= 0 ? chunk_buckets[bid].clip_id : -1);
		if (clip_id >= 0 && !dirty_clips.has(clip_id)) {
			dirty_clips.push_back(clip_id);
		}
		if (own_clip >= 0) {
			if (own_ops != 0 && own_ops == non_bucket_chunk_hash[cid]) {
				continue;
			}
			non_bucket_chunk_hash[cid] = own_ops;
			const int32_t body = chunk_clips[own_clip].body_bucket;
			if (body >= 0 && first_time(body)) {
				dirty_buckets.push_back(body);
			}
			if (bid < 0) {
				continue;
			}
		}
		if (bid < 0) {
			// A container chunk rebuilt only because a descendant changed (layout/sensitivity) may have identical own ops.
			if (cid >= non_bucket_chunk_hash.size() || non_bucket_chunk_hash[cid] == 0 || cid >= p_list.chunks.size() || !p_list.chunks[cid]) {
				return PAINT_REPLAY_CONTAINER_UNHASHED;
			}
			if (_hash_chunk_own_ops(_chunk(p_list, cid)) != non_bucket_chunk_hash[cid]) {
				if (cid < chunk_to_layer.size() && chunk_to_layer[cid] >= 0 && _patch_chunk_layer(cid, p_list)) {
					layers_patched++;
					continue;
				}
				return PAINT_REPLAY_LAYER_NOT_PATCHABLE;
			}
			continue;
		}
		if (first_time(bid)) {
			for (int k = 0; k < MAX(chunk_buckets[bid].pieces, 1); k++) {
				dirty_buckets.push_back(bid + k);
			}
		}
	}

	stats = Stats();
	rows_dirty = false;
	alloc_failed = false;

	for (int32_t clip_id : dirty_clips) {
		if (!_update_chunk_clip(chunk_clips[clip_id], p_list)) {
			active_tables = nullptr;
			using_chunk_ops = false;
			return PAINT_REPLAY_CLIP_NOT_UPDATABLE;
		}
	}
	for (int32_t bid : dirty_buckets) {
		if (!_update_chunk_bucket(chunk_buckets[bid], p_list, chunk_buckets[bid].clip_id >= 0)) {
			active_tables = nullptr;
			using_chunk_ops = false;
			return PAINT_REPLAY_BUCKET_NOT_UPDATABLE;
		}
	}

	active_tables = nullptr;
	using_chunk_ops = false;
	stack.clear();
	stats.chunks_patched = (int)dirty_buckets.size();
	stats.kept += (int)chunk_buckets.size() - (int)dirty_buckets.size() + layers_patched; // (a layer set in place keeps everything in it)
	stats.chunk_fast_path = true;
	stats.layers_patched = layers_patched;
	stats.untouched = dirty_buckets.is_empty() && dirty_clips.is_empty() && layers_patched == 0;
	stats.rows = _count_rows_used();
	if (ambient_dirty) {
		_refresh_ambients();
	}
	if (rows_dirty) {
		_upload();
	}
	return PAINT_REPLAY_FAST_PATH;
}

// ---- Replay

void CanvasPainter::replay(const LayoutTree &p_tree, const DisplayList &p_list, RID p_parent, bool p_full) {
#ifdef HTML_UI_GDEXTENSION
	struct CaptureRefresh { // however the replay returns
		CanvasPainter *painter;
		~CaptureRefresh() { painter->_refresh_captures(); }
	} capture_refresh{ this };
#endif
	tree = &p_tree;
	list = &p_list;
	active_tables = nullptr;
	using_chunk_ops = false;
	if (!is_available() || !p_parent.is_valid()) {
		clear();
		return;
	}
	msdf_resolved.clear();
	const bool rejoining = rejoin_due;
	rejoin_due = false;

	if (p_full || !root) {
		lone_chunks.clear();
		cut_chunks.clear();
	}
	const bool use_chunks = chunk_replay_enabled && p_list.chunks_valid && !track_repaints;
	PaintReplayReason why = !use_chunks ? PAINT_REPLAY_NO_CHUNKS : PAINT_REPLAY_NOT_READY; // (why the changed chunks are not just set in place)
	bool carry_rows_dirty = false;
	if (use_chunks && !p_full && root && parent_item == p_parent && ops_texture.is_valid() && chunk_map_valid) {
		const bool same_build = (last_list_ptr == &p_list && last_list_serial == p_list.build_serial);
		if (!rejoining && (same_build || (!p_list.structure_changed && p_list.changed_chunks.is_empty()))) {
			last_list_ptr = &p_list;
			last_list_serial = p_list.build_serial;
			stats = Stats();
			stats.rows = _count_rows_used();
			stats.untouched = true;
			stats.chunk_fast_path = true;
			_count_replay(PAINT_REPLAY_UNTOUCHED);
			return;
		}
		const bool regroup = _choose_bucket_size(p_list) || regroup_lone || rejoining;
		regroup_lone = false;
		if (regroup) {
			why = PAINT_REPLAY_REGROUP;
		} else if (p_list.structure_changed) {
			why = PAINT_REPLAY_STRUCTURE_CHANGED;
		} else {
			why = _try_replay_changed_chunks(p_tree, p_list);
			if (why == PAINT_REPLAY_FAST_PATH) {
				last_list_ptr = &p_list;
				last_list_serial = p_list.build_serial;
				_count_replay(why);
				return;
			}
		}
		carry_rows_dirty = rows_dirty;
	}

	if (use_chunks) {
		_build_specs_chunks(p_tree, p_list);
	} else {
		p_list.ensure_flat();
		chunk_map_valid = false;
		chunk_buckets.clear();
		chunk_to_bucket.clear();
		chunk_to_clip.clear();
		chunk_clips.clear();
		chunk_to_layer.clear();
		chunk_layers.clear();
		non_bucket_chunk_hash.clear();
		_clear_elided();
		_build_specs(p_tree, p_list);
	}
	stats = Stats();
	stats.hot_cuts = hot_runs;
	stats.buckets_reused = buckets_reused;
	bool full = p_full || !root || parent_item != p_parent || !ops_texture.is_valid();
	if (full) {
		why = p_full ? PAINT_REPLAY_FULL_REQUESTED : PAINT_REPLAY_FULL_NEW_CANVAS;
	}
	parent_item = p_parent;
	rows_dirty = carry_rows_dirty;
	alloc_failed = false;
	if (!full) {
		if (root->content == specs[0].content && !rows_dirty) {
			if (use_chunks) {
				// _build_specs_chunks() replaced chunk_buckets with unbound entries. The tree is what the specs say (the content keys are
				// equal), so each bucket is bound to the node that has its key and the maps stay valid: the next change takes the fast path
				// instead of a replay of the whole list (task 711). A node that does not match stays unbound, which is only slower.
				_bind_kept(root, 0);
				_rebuild_chunk_to_bucket(p_list);
				chunk_map_valid = true;
				last_list_ptr = &p_list;
				last_list_serial = p_list.build_serial;
			}
			active_tables = nullptr;
			using_chunk_ops = false;
			stats.rows = _count_rows_used(); // Nothing changed: no item is touched, nothing is uploaded.
			stats.untouched = true;
			_count_replay(why);
			return;
		}
		// A page near the end of its data texture grows the texture before the replay places anything, so a list that fills up does not
		// cross its capacity in the middle of a replay and record every item again (PNT-14).
		if (grow_in_place && rows_used_count * 4 > tex_rows * tex_pages * 3) {
			int rows = 1;
			for (const Spec &spec : specs) {
				if (spec.kind == Node::RUN) {
					rows += spec.fill ? 0 : _run_rows(spec.op_begin, spec.op_end);
				} else if (spec.kind == Node::CLIP) {
					_select_tables(spec.op_begin);
					rows += _clip_rows(_op_at(spec.op_begin));
				} else {
					rows += _layer_rows(spec);
				}
			}
			_grow_in_place(rows + rows / 4 + 16);
		}
		_reconcile(root, 0);
		root->content = specs[0].content;
		full = alloc_failed;
		if (full) {
			why = PAINT_REPLAY_FULL_OUT_OF_ROWS;
		}
	}
	if (full) {
		_clear_tree();
		if (use_chunks) {
			_build_specs_chunks(p_tree, p_list);
		}
		stats = Stats();
		stats.full = true;
		alloc_failed = false;
		int rows = 1;
		for (const Spec &spec : specs) {
			if (spec.kind == Node::RUN) {
				rows += spec.fill ? 0 : _run_rows(spec.op_begin, spec.op_end);
			} else if (spec.kind == Node::CLIP) {
				_select_tables(spec.op_begin);
				rows += _clip_rows(_op_at(spec.op_begin));
			} else {
				rows += _layer_rows(spec);
			}
		}
		_ensure_capacity(rows + rows / 4 + 16);
		root = memnew(Node);
		root->kind = Node::ROOT;
		if (page_material.is_valid()) {
			_setup_page_viewport(p_parent);
		} else {
			root->item = _new_item(p_parent);
		}
		root->light_mask = light_mask;
		// Sibling canvas items sort by draw index, and a child Control of the view has its child index (0 for the first):
		// the page must sort below all of them, or the Control at index 0 ties with it and draws under the page.
		RenderingServer::get_singleton()->canvas_item_set_draw_index(root_group ? root->extra_item : root->item, -1);
		if (brightness != 1.0f) {
			RenderingServer::get_singleton()->canvas_item_set_modulate(root->item, Color(brightness, brightness, brightness, 1.0f));
		}
		root->content = specs[0].content;
		stats.created++;
		_reconcile(root, 0);
		ERR_FAIL_COND_MSG(alloc_failed, "HtmlView: this page has more to draw than one display list can hold, so it is not drawn. Show less at once: hide what is off screen (display: none, or content-visibility: auto on long lists), or split the screen into smaller pages.");
	}
	if (use_chunks && !alloc_failed) {
		_rebuild_chunk_to_bucket(p_list);
		chunk_map_valid = true;
		last_list_ptr = &p_list;
		last_list_serial = p_list.build_serial;
	}
	_count_replay(why);
	active_tables = nullptr;
	using_chunk_ops = false;
	stack.clear();
	_relink_shared();
	stats.rows = _count_rows_used();
	if (ambient_dirty) {
		_refresh_ambients();
	}
	if (rows_dirty) {
		_upload();
	}
}

#ifdef HTML_UI_GDEXTENSION

// Visibility layers order what a capture draws: everything from the n-th reader of a canvas on (in draw order) has layer bit n, and the
// capture of that reader culls bits n and up. A canvas item with a layer outside a viewport's cull mask takes its children with it,
// and they have the same bit or a higher one.
void CanvasPainter::_refresh_captures() {
	if (!has_backdrop_readers || !root || RenderingServer::get_singleton()->get_current_rendering_method() == "gl_compatibility") {
		return; // Compatibility's copy keeps alpha
	}
	int readers = 0;
	_capture_walk(root, root->viewport.is_valid() ? root : nullptr, 1, readers, false);
}

void CanvasPainter::_capture_walk(Node *p_node, Node *p_context, int p_layer, int &r_readers, bool p_in_group) {
	RenderingServer *rs = RenderingServer::get_singleton();
	int layer = 1 << MIN(r_readers, 30);
	// A group inside a group does not work, so a reader inside one keeps the copy of the target.
	const bool capture = p_node->reads_backdrop && p_context && !p_in_group && p_node->extra_item.is_valid() && r_readers < 30;
	if (capture) {
		r_readers++;
		layer = 1 << r_readers;
	}
	if (p_node->layer != layer) {
		p_node->layer = layer;
		if (p_node->item.is_valid()) {
			rs->canvas_item_set_visibility_layer(p_node->item, layer);
		}
		if (p_node->extra_item.is_valid()) {
			rs->canvas_item_set_visibility_layer(p_node->extra_item, layer);
		}
	}
	if (capture) {
		_capture_setup(p_node, p_context);
	} else if (p_node->capture.is_valid()) {
		_capture_release(p_node);
	}
	if (p_node->viewport.is_valid() && p_node != p_context) {
		// Its children are drawn into a viewport of their own.
		int inner = 0;
		for (Node *child : p_node->children) {
			_capture_walk(child, p_node, 1, inner, false);
		}
		return;
	}
	for (Node *child : p_node->children) {
		_capture_walk(child, p_context, layer, r_readers, p_in_group || p_node->is_group);
	}
}

void CanvasPainter::_capture_setup(Node *p_node, Node *p_context) {
	RenderingServer *rs = RenderingServer::get_singleton();
	Vector2i size(p_context->vp_width, p_context->vp_height);
	if (p_context == root) {
		const float scale = MAX(render_scale, 0.1f);
		size = Vector2i(MAX(1, (int)Math::ceil(page_size.x * scale)), MAX(1, (int)Math::ceil(page_size.y * scale)));
	}
	if (size.x <= 0 || size.y <= 0) {
		return;
	}
	if (!p_node->capture.is_valid()) {
		p_node->capture = rs->viewport_create();
		rs->viewport_set_transparent_background(p_node->capture, true);
		rs->viewport_set_clear_mode(p_node->capture, RSE::VIEWPORT_CLEAR_ALWAYS);
		rs->viewport_set_disable_3d(p_node->capture, true);
		rs->viewport_set_active(p_node->capture, true);
		rs->viewport_set_parent_viewport(p_node->capture, p_context->viewport); // drawn before the viewport that samples it
		rs->viewport_attach_canvas(p_node->capture, p_context->canvas);
		rs->viewport_set_update_mode(p_node->capture, RSE::VIEWPORT_UPDATE_WHEN_VISIBLE);
		p_node->capture_item = _new_item(p_node->extra_item);
		p_node->capture_material = rs->material_create();
		rs->material_set_shader(p_node->capture_material, capture_shader());
		rs->material_set_param(p_node->capture_material, "capture", rs->viewport_get_texture(p_node->capture));
		rs->canvas_item_set_material(p_node->capture_item, p_node->capture_material);
		rs->canvas_item_add_rect(p_node->capture_item, Rect2(-1e5, -1e5, 2e5, 2e5), Color(1, 1, 1, 1));
	}
	rs->canvas_item_set_visibility_layer(p_node->capture_item, p_node->layer);
	rs->viewport_set_canvas_cull_mask(p_node->capture, (uint32_t)p_node->layer - 1);
	if (p_node->capture_size != size) {
		p_node->capture_size = size;
		rs->viewport_set_size(p_node->capture, size.x, size.y);
	}
	rs->canvas_item_set_copy_to_backbuffer(p_node->item, false, Rect2());
	rs->canvas_item_set_canvas_group_mode(p_node->extra_item, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 0.0f, false, 0.0f, p_node->reads_mipmaps);
	// A layer that renders once would keep the picture it took before the capture's first frame.
	if (p_context != root && p_context->vp_static) {
		p_context->vp_static = false;
		rs->viewport_set_update_mode(p_context->viewport, RSE::VIEWPORT_UPDATE_WHEN_VISIBLE);
	}
}

// The reader of mip levels of a blurring filter group (MIP_READER_SHADER), for Compatibility only.
void CanvasPainter::_set_mip_reader(Node *p_node, bool p_wanted) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	if (!p_wanted || rs->get_current_rendering_method() != "gl_compatibility") {
		if (p_node->mip_item.is_valid()) {
			rs->free_rid(p_node->mip_item);
			p_node->mip_item = RID();
		}
		return;
	}
	if (!p_node->mip_item.is_valid()) {
		p_node->mip_item = rs->canvas_item_create();
		rs->canvas_item_set_parent(p_node->mip_item, p_node->item);
		rs->canvas_item_set_draw_index(p_node->mip_item, -1); // before everything the group holds
		rs->canvas_item_set_visibility_layer(p_node->mip_item, 0xffffffff); // captures draw the group too
		rs->canvas_item_set_material(p_node->mip_item, mip_reader_material());
	}
	// Its rectangle covers any target, so the group's does too and the engine makes the levels of the whole target: stock's levels
	// of a part of it are shifted and have stale rows (the fork rounds each level's region outwards, task 619).
	rs->canvas_item_clear(p_node->mip_item);
	rs->canvas_item_add_rect(p_node->mip_item, Rect2(-1e6, -1e6, 2e6, 2e6), Color(1, 1, 1, 1));
}

void CanvasPainter::_capture_release(Node *p_node) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !p_node->capture.is_valid()) {
		return;
	}
	rs->free_rid(p_node->capture_item);
	rs->free_rid(p_node->capture_material);
	rs->free_rid(p_node->capture);
	p_node->capture = RID();
	p_node->capture_size = Vector2i();
}

#endif // HTML_UI_GDEXTENSION

void CanvasPainter::_count_replay(PaintReplayReason p_reason) {
	last_replay = p_reason;
	if (replay_counts.is_empty()) {
		replay_counts.resize(PAINT_REPLAY_COUNT);
		replay_counts.fill(0);
	}
	replay_counts.write[p_reason]++;
}

int CanvasPainter::count_items() const {
	if (!root) {
		return 0;
	}
	int n = 0;
	LocalVector<const Node *> todo;
	todo.push_back(root);
	while (!todo.is_empty()) {
		const Node *node = todo[todo.size() - 1];
		todo.resize(todo.size() - 1);
		if (node != root) {
			n++;
		}
		for (const Node *c : node->children) {
			todo.push_back(c);
		}
	}
	return n;
}

void CanvasPainter::get_viewport_rids(LocalVector<RID> &r_rids) const {
	if (!root) {
		return;
	}
	LocalVector<const Node *> todo;
	todo.push_back(root);
	while (!todo.is_empty()) {
		const Node *node = todo[todo.size() - 1];
		todo.resize(todo.size() - 1);
		if (node->kind == Node::VIEWPORT && node->viewport.is_valid()) {
			r_rids.push_back(node->viewport);
		}
		for (const Node *c : node->children) {
			todo.push_back(c);
		}
	}
}

int CanvasPainter::_count_rows_used() const {
	return rows_used_count;
}

void CanvasPainter::_upload() {
	if (!ops_texture.is_valid()) {
		return;
	}
	// Only the rows written since the last upload, unless they are most of the texture.
	const int width = 64 * tex_pages;
	dirty_rows.sort();
	Vector<Vector2i> spans;
	int rows = 0;
	for (const Vector2i &d : dirty_rows) {
		const int last = spans.size() - 1;
		if (last >= 0 && d.x <= spans[last].x + spans[last].y) {
			const int grown = MAX(spans[last].y, d.x + d.y - spans[last].x);
			rows += grown - spans[last].y;
			spans.write[last].y = grown;
		} else {
			spans.push_back(d);
			rows += d.y;
		}
	}
	if (rows * 2 > tex_rows || rows == 0) {
		Ref<Image> img = Image::create_from_data(width, tex_rows, false, Image::FORMAT_RGBA8, ops_bytes);
		RenderingServer::get_singleton()->texture_2d_update(ops_texture, img);
		stats.uploaded_rows = tex_rows;
	} else {
		const size_t row_bytes = (size_t)width * 4;
		Vector<uint8_t> packed;
		packed.resize(rows * row_bytes);
		uint8_t *w = packed.ptrw();
		for (const Vector2i &s : spans) {
			memcpy(w, ops_bytes.ptr() + s.x * row_bytes, s.y * row_bytes);
			w += s.y * row_bytes;
		}
		RenderingServer::get_singleton()->texture_2d_update_rows(ops_texture, packed, spans);
		stats.uploaded_rows = rows;
	}
	dirty_rows.clear();
	stats.uploaded = true;
	rows_dirty = false;
}

} // namespace HtmlUI
