/**************************************************************************/
/*  clip_geometry.h                                                       */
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

#include "display_list.h"

namespace HtmlUI {

// clip-path, resolved against a box: the shape in view space (the coordinates the boxes' border rects are in). Used by the display
// list builder (what to clip with) and by hit testing (what is still inside).
struct ResolvedClip {
	enum Kind : uint8_t {
		NONE, // nothing clips
		ROUNDED, // `shape`: a rectangle with elliptical corners (inset(), circle(), ellipse(), a geometry box)
		POLYGON, // `points`: rings of vertices, each ending on its first vertex and followed by a break (MAX_POINTS in all)
		URL, // an SVG clipPath reference: not supported, so it clips nothing
	};
	static constexpr int MAX_POINTS = 120;
	static constexpr float BREAK = 1.0e30f;
	Kind kind = NONE;
	RoundedRect shape;
	LocalVector<Vector2> points;
	bool evenodd = false;
	Rect2 bounds;

	// Whether p_point is inside the shape (the boundary counts).
	bool contains(const Vector2 &p_point) const;
};

// The box's shape for a geometry box (0 border, 1 padding, 2 content, 3 margin), with the radii border-radius gives it.
RoundedRect html_ui_geometry_box_shape(const Box &p_box, const ComputedStyle &p_style, int p_box_kind);
RoundedRect html_ui_make_border_shape(const Box &p_box, const ComputedStyle &p_style);
// The same for a rectangle whose radii are resolved and scaled against p_radius_size: what is painted is the pixel-snapped box, and Blink
// takes percentages and the overflow scale from the snapped size (a 21.25 px circle is drawn 21 px wide with a radius of 10.5).
RoundedRect html_ui_make_border_shape(const Rect2 &p_rect, const Vector2 &p_radius_size, const ComputedStyle &p_style);
// How many border shapes had a radius to resolve (a box with none is the plain rectangle at once), for tests.
uint64_t html_ui_border_radius_resolves();
RoundedRect html_ui_inset_shape(const RoundedRect &p_shape, const EdgeSizes &p_edges);

// The clip-path of a box. False (r_out.kind NONE) when there is none or it clips nothing.
bool html_ui_resolve_clip_path(const Box &p_box, const ComputedStyle &p_style, ResolvedClip &r_out);

// path(): the SVG path data flattened to rings (see ResolvedClip::points), offset by p_origin. False for data that does not parse.
bool html_ui_flatten_svg_path(const String &p_data, const Vector2 &p_origin, LocalVector<Vector2> &r_points);
// How many times a path's text has been parsed and flattened (a repeat of the same text is a lookup), and, for tests, the cache turned off.
uint64_t html_ui_path_flatten_count();
void html_ui_set_path_cache_for_test(bool p_enabled);

// Point-in-rounded-rectangle (the boundary counts), the corners being quarter ellipses.
bool html_ui_rounded_rect_has_point(const RoundedRect &p_shape, const Vector2 &p_point);

} // namespace HtmlUI
