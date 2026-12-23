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
};

inline LayoutWorkStats &layout_work() {
	static LayoutWorkStats s;
	return s;
}

} // namespace HtmlUI
