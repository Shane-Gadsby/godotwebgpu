/**************************************************************************/
/*  paint_debug.h                                                         */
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

#include "core/templates/vector.h"

// The debug views of what a view paints, made from its display list (so they are testable without a canvas): the bounds of each paint
// op, and the overdraw map, how many painted layers cover each part of the view.

namespace HtmlUI {

// The area an op draws on, in the space of the layer it is in (a layer's own transform is not applied); an empty rect when the op
// draws nothing visible (a transparent box without borders, a slot, a clip).
Rect2 paint_op_bounds(const LayoutTree &p_tree, const PaintOp &p_op);

struct OverdrawRect {
	Rect2 rect; // View space.
	int layers = 0; // How many painted ops cover it (at least 1).
};

struct OverdrawResult {
	Vector<OverdrawRect> rects; // Horizontal runs of cells with the same layer count, row by row; uncovered cells are left out.
	int max_layers = 0;
	int64_t covered_area = 0; // Area (px^2, at cell resolution) with at least one layer.
	int64_t layer_area = 0; // Area summed over the layers: covered_area when nothing overlaps.
	int64_t overdrawn_area = 0; // Area with two layers or more.
	float average_layers() const { return covered_area > 0 ? (float)((double)layer_area / (double)covered_area) : 0.0f; }
};

// Counts the layers over each p_cell x p_cell cell of a view of p_size. Rounded and rectangular clips (their bounds) and layer
// transforms (the bounds of the transformed rect) are honoured. An op counts once per cell whatever its shape inside the bounds.
void compute_overdraw(const LayoutTree &p_tree, const DisplayList &p_list, const Size2 &p_size, int p_cell, OverdrawResult &r_result);

// The tint of a cell with this many layers: 1 blue, 2 green, 3 yellow, 4 orange, 5 and more red (all translucent).
Color overdraw_color(int p_layers);

} // namespace HtmlUI
