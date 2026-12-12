/**************************************************************************/
/*  layout_frame.h                                                        */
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

#include "layout_tree.h"

#include "servers/text/text_server.h"

// Writing modes: how the layout runs a vertical box (task 186).
//
// Every layout algorithm in this module (block, inline, flex, grid, table, positioned) works with a horizontal inline axis and a block
// axis that runs down, in the frame of the box it lays out. A box with a vertical writing mode is laid out in the same way, in a
// "logical frame": its width is the physical height, its top is where its blocks start, and the algorithms see the box's style as
// the style of a horizontal box (`relabel_style()`: width and height swapped, the physical sides renamed for the flow). When the
// box is done its geometry is turned into the physical one (`FrameXf`), together with everything below it that was laid out in its
// frame. A box of another flow inside it was laid out in its own frame and converted when it was placed (`LayoutEngine::layout_cross()`).
//
// The four frames, as the page sees them (a logical point is x along the line, y across the lines):
//   FRAME_H    horizontal-tb: the page itself.
//   FRAME_RL   vertical-rl and sideways-rl: lines run down the page and stack from the right; a quarter turn clockwise.
//   FRAME_LR   vertical-lr: lines run down the page and stack from the left; the page transposed.
//   FRAME_SLR  sideways-lr: lines run up the page and stack from the left; a quarter turn counter-clockwise.
// The direction property stays inside the frame: a right-to-left line starts at the logical right (the bottom of the page).

namespace HtmlUI {

enum FlowFrame : uint8_t {
	FRAME_H = 0,
	FRAME_RL = 1,
	FRAME_LR = 2,
	FRAME_SLR = 3,
};

_FORCE_INLINE_ uint8_t frame_of_writing_mode(uint8_t p_writing_mode) {
	switch (p_writing_mode) {
		case WRITING_MODE_VERTICAL_RL:
		case WRITING_MODE_SIDEWAYS_RL:
			return FRAME_RL;
		case WRITING_MODE_VERTICAL_LR:
			return FRAME_LR;
		case WRITING_MODE_SIDEWAYS_LR:
			return FRAME_SLR;
		default:
			return FRAME_H;
	}
}
_FORCE_INLINE_ bool frame_vertical(uint8_t p_frame) {
	return p_frame != FRAME_H;
}

// An affine map between the box-relative coordinates of two frames: x' = a*x + b*y + tx, y' = c*x + d*y + ty, with a, b, c and d in
// {-1, 0, 1}, so every rectangle stays one.
struct FrameXf {
	int a = 1, b = 0, c = 0, d = 1;
	float tx = 0.0f, ty = 0.0f;

	bool is_identity() const { return a == 1 && b == 0 && c == 0 && d == 1 && tx == 0.0f && ty == 0.0f; }
	Vector2 point(const Vector2 &p_p) const { return Vector2((float)a * p_p.x + (float)b * p_p.y + tx, (float)c * p_p.x + (float)d * p_p.y + ty); }
	Vector2 vec(const Vector2 &p_v) const { return Vector2((float)a * p_v.x + (float)b * p_v.y, (float)c * p_v.x + (float)d * p_v.y); }
	Vector2 size(const Vector2 &p_s) const { return Vector2(Math::abs((float)a) * p_s.x + Math::abs((float)b) * p_s.y, Math::abs((float)c) * p_s.x + Math::abs((float)d) * p_s.y); }
	Rect2 rect(const Rect2 &p_r) const;
	// The sides of a box go to the sides their outward normals map to.
	EdgeSizes edges(const EdgeSizes &p_e) const;
	FrameXf inverse() const;
	// Applies this map, then p_next.
	FrameXf then(const FrameXf &p_next) const;
	// A baseline, the line y = v (or x = v, p_is_x): where it is, and which kind it is, after the map.
	void baseline(float p_value, bool p_is_x, float &r_value, bool &r_is_x) const;
};

// The map from a frame's box-relative coordinates to the page's, for a box of logical size p_size (and the other way).
FrameXf frame_to_physical(uint8_t p_frame, const Vector2 &p_logical_size);
FrameXf physical_to_frame(uint8_t p_frame, const Vector2 &p_physical_size);

// The physical side (0 top, 1 right, 2 bottom, 3 left) each logical side (top is where blocks start, left is where lines start in
// left-to-right text) of a frame is.
int frame_side(uint8_t p_frame, int p_logical_side);

// `p_src`, a style as seen from frame p_from (the physical style when it is FRAME_H), as seen from frame p_to: the physical sides
// renamed, and with the axes swapped (width and height, overflow, aspect-ratio...) when one frame is vertical and the other is not.
void relabel_style(ComputedStyle &r_dst, const ComputedStyle &p_src, uint8_t p_from, uint8_t p_to);

// The sides of an EdgeSizes given in frame p_from, in frame p_to.
EdgeSizes relabel_edges(const EdgeSizes &p_edges, uint8_t p_from, uint8_t p_to);

// ---- Text orientation (CSS Writing Modes 4 section 5.1, UAX #50) ----

// A character that stays upright in vertical text with `text-orientation: mixed` (Vertical_Orientation U, Tu or Tr: Tr characters
// are shown with the font's vertical form, which the shaping asks for with the `vert` feature).
bool vertical_char_upright(char32_t p_c);
// Whether a character is set upright for a text-orientation. Sideways: never; upright: always except where the text server cannot.
bool char_is_upright(char32_t p_c, uint8_t p_text_orientation);

// The advance of an upright glyph along the line: the font's vertical advance when it has vertical metrics (a full-width glyph: one
// em), else the height of its content area, as HarfBuzz (and so Chrome) takes it. Layout and paint both ask.
float upright_glyph_advance(class TextServer *p_ts, const Glyph &p_glyph);

} // namespace HtmlUI
