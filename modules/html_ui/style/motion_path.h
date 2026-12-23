/**************************************************************************/
/*  motion_path.h                                                         */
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

#include "transform_matrix.h"

// CSS Motion Path 1: where along its path an element is (offset-path, offset-distance, offset-position), which way it faces
// (offset-rotate) and which of its points sits on the path (offset-anchor), as a matrix in the element's transform. The geometry follows
// Chrome's: a path() is measured from the element's own border box, a ray or a shape from the containing block's box.

namespace HtmlUI {

// The boxes of the element's containing block, in the layout coordinates the element's own border rect is in.
struct MotionBoxes {
	bool valid = false;
	Rect2 border;
	Rect2 padding;
	Rect2 content;
	// The containing block is the initial one (an element whose box is the root's, or an absolute or fixed box with no positioned
	// ancestor): Chrome's zero-offset behaviour below does not apply there.
	bool initial_containing_block = false;
	// offset-path: url(#id): the path data of the SVG element the fragment names, in the element's user units, resolved by whoever knows
	// the document (layout/transform_context.cpp). Empty when there is no such element or it has no geometry: the path is then empty
	// and the element sits with its anchor on the origin of the path, as in Chrome.
	String url_path;
};

// The matrix of the motion, in the element's own coordinates (its border box top left is the origin of translation, p_style's
// transform-origin the point it turns about): translate(point - origin) rotate(angle) translate(origin - anchor). False when the
// style moves nothing (no path, a url() that is not a #fragment, a path that does not parse).
bool css_motion_matrix(const ComputedStyle &p_style, const Rect2 &p_border_rect, const MotionBoxes &p_boxes, Matrix4 &r_matrix);

// Path data as getComputedStyle() writes it: absolute commands, one space between the parts ("M 10 10 L 60 10 H 80 Z"). Empty when the data
// does not parse.
String css_svg_path_canonical(const String &p_data);
// Two paths with the same commands blended number by number (the flags of an arc must match). False when their structure differs.
bool css_svg_path_lerp(const String &p_a, const String &p_b, double p_t, String &r_out);

// The position on the path and the direction of travel (degrees, clockwise from the positive x axis) at p_distance, for tests and
// tools. p_length gets the length of the path (what a percentage of offset-distance is of).
bool css_motion_point(const ComputedStyle &p_style, const Rect2 &p_border_rect, const MotionBoxes &p_boxes, Vector2 &r_point, double &r_angle, double &r_length);

// What the motion code did, for tests and tuning (task 691): counted only between css_motion_stats_enable(true) and (false), by whoever
// asks, on one thread.
struct MotionPathStats {
	uint64_t queries = 0; // matrices and points asked for
	uint64_t outline_builds = 0; // a path or shape turned into a flattened outline (a circle has none: it is a formula)
	uint64_t path_parses = 0; // path data read
	uint64_t outline_points = 0; // points those outlines were made of
};
void css_motion_stats_enable(bool p_enable);
// For tests and timing: false makes every query read and flatten its path again, and a circle a polygon, as before the outlines were kept.
void css_motion_optimise_enable(bool p_enable);
// Frees the outlines kept (at exit).
void css_motion_cache_clear();
MotionPathStats css_motion_stats();
void css_motion_stats_reset();

} // namespace HtmlUI
