/**************************************************************************/
/*  layout_work_stats.h                                                   */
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

#include "core/typedefs.h"

namespace HtmlUI {

// What the layout did that the intrinsic widths and the view's minimum size are about, counted (tasks 700, 701, 707 TXT-3). Tests assert them
// (`[HtmlUI][IntrinsicWork]`); a count that grows with the frames of a page and not with what changed in it is the thing to look for. The main
// thread only, as the layout is.
struct LayoutWorkStats {
	int64_t intrinsic_computes = 0; // intrinsic_border_width(): a box's min-content or max-content width worked out (not answered from the box's cache)
	int64_t inline_intrinsics = 0; // inline_intrinsic(): the inline content of a box measured (each builds the paragraph at least once)
	int64_t table_grids = 0; // table_intrinsic_width(): the grid of a table built to measure its columns
	int64_t full_layouts = 0; // layouts of a whole page made from the initial containing block, in any tree (the view's and its scratch tree)
	int64_t incremental_layouts = 0; // layouts that went on from the tree as it was, in any tree
	int64_t measured_without_layout = 0; // pages whose min-content width came from the box tree alone (measure_min_content_width())
	int64_t min_size_layouts = 0; // layouts of the page made in the view's scratch tree to find its minimum size
	int64_t min_size_trees = 0; // scratch layout trees (and engines) a view made
	int64_t min_size_answers = 0; // minimum sizes answered from the layout the view had just made, or from the last measurement, with no layout
	// Tables, grids and columns (tasks 702 and 704).
	int64_t table_grid_builds = 0; // build_grid(): the cell grid of a table made from the box tree, for any reason
	int64_t table_cells_laid_out = 0; // table cells whose content was laid out (not answered from the layout cache)
	int64_t table_cells_kept = 0; // table cells answered from the layout cache
	int64_t table_cells_measured = 0; // table cells whose min-content and max-content widths were asked for (the content part of measure_cells())
	int64_t table_row_cell_visits = 0; // cells looked at while the row heights were worked out
	int64_t grid_setups = 0; // GridLayout::prepare(): template expansion, item collection, placement and the tracks built
	int64_t grid_contributions = 0; // contribution(): an item asked what it adds to a track
	int64_t grid_height_measures = 0; // an item laid out to find its height for a track (measure_content_height(), not answered from the item)
	int64_t grid_axes_sized = 0; // size_axis(): one axis of a grid sized
	int64_t grid_tracks_sized = 0; // the tracks of those axes, added up
	int64_t mc_mark_visits = 0; // multicol: boxes visited looking for table rows to keep whole
	int64_t mc_line_steps = 0; // multicol: line tops compared while moving inline content into columns
};

inline LayoutWorkStats &layout_work() {
	static LayoutWorkStats s;
	return s;
}

} // namespace HtmlUI
