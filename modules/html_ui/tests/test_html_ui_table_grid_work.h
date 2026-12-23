/**************************************************************************/
/*  test_html_ui_table_grid_work.h                                        */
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

#include "core/os/os.h"
#include "core/string/print_string.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/layout/layout_work_stats.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 702 (item 25 of the first-principles review): tables take their cells from the layout cache, find the row heights in one pass and do not
// measure the content of a fixed table. Each case counts the work (layout/layout_work_stats.h) and asserts the count that follows; the counts
// before are in the pending note.

namespace TestHtmlUITableGridWork {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_css, const String &p_body, int p_w = 1600, int p_h = 900) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(p_w, p_h));
	view->add_stylesheet_string(p_css);
	view->load_html_string(p_body);
	return view;
}

// R rows of C cells: a header row with long headings (they set the column widths) and body cells of one or two lines (a newline in `pre-line`
// text), a block in each cell and the four kinds of vertical alignment, so that a taller cell changes what its row mates are shifted by.
static String table_page(int p_rows, int p_cols, bool p_fixed, const char *p_edit_text = nullptr, int p_edit_row = -1, int p_edit_col = -1) {
	String h = "<!DOCTYPE html><table id='t' class='t";
	h += p_fixed ? " fx" : "";
	h += "'><tr>";
	for (int c = 0; c < p_cols; c++) {
		h += vformat("<th>Column %d heading text</th>", c);
	}
	h += "</tr>";
	for (int r = 1; r < p_rows; r++) {
		h += "<tr>";
		for (int c = 0; c < p_cols; c++) {
			const bool two = (r * 7 + c) % 5 == 0;
			String text = vformat("r%d c%d", r, c) + (two ? "\nsecond" : "");
			if (p_edit_text && r == p_edit_row && c == p_edit_col) {
				text = p_edit_text;
			}
			h += vformat("<td class='v%d' id='c%d_%d'><div id='d%d_%d'>%s</div></td>", c % 4, r, c, r, c, text);
		}
		h += "</tr>";
	}
	return h + "</table>";
}

static const char *TABLE_CSS = "body{margin:0;font:14px sans-serif}.t{border-spacing:2px}.t td,.t th{padding:2px 4px;white-space:pre-line}.v1{vertical-align:top}.v2{vertical-align:bottom}.v3{vertical-align:baseline}.fx{table-layout:fixed;width:3000px}";

struct TableRun {
	int64_t laid_out = 0;
	int64_t kept = 0;
	int64_t measured = 0;
	int64_t visits = 0;
	int64_t computes = 0;
	int64_t builds = 0;
};

static TableRun table_delta(const LayoutWorkStats &p_start) {
	TableRun r;
	r.laid_out = layout_work().table_cells_laid_out - p_start.table_cells_laid_out;
	r.kept = layout_work().table_cells_kept - p_start.table_cells_kept;
	r.measured = layout_work().table_cells_measured - p_start.table_cells_measured;
	r.visits = layout_work().table_row_cell_visits - p_start.table_row_cell_visits;
	r.computes = layout_work().intrinsic_computes - p_start.intrinsic_computes;
	r.builds = layout_work().table_grid_builds - p_start.table_grid_builds;
	return r;
}

// Task 702 (GRID-5, GRID-11, GRID-17): a table of 30 rows of 20 cells.
TEST_CASE("[HtmlUI][TableWork] a table's first layout lays each cell out once and finds each row height from its cells") {
	const LayoutWorkStats start = layout_work();
	HtmlView *view = make_view(TABLE_CSS, table_page(30, 20, false));
	view->update_now();
	const TableRun r = table_delta(start);
	MESSAGE("702 first layout of 30x20: ", r.laid_out, " cells laid out, ", r.measured, " measured, ", r.visits, " cell visits for the rows, ", r.builds, " grids built, ", r.computes, " widths worked out");
	CHECK_MESSAGE(r.laid_out <= 600 + 20, "cells laid out: ", r.laid_out);
	CHECK_MESSAGE(r.visits <= 600 * 2, "cell visits finding the row heights (30 rows of 20 cells: 600 for one pass): ", r.visits);
	memdelete(view);
}

TEST_CASE("[HtmlUI][TableWork] one edited cell of a table lays out that cell, and the table is what a fresh layout gives") {
	HtmlView *view = make_view(TABLE_CSS, table_page(30, 20, false));
	view->update_now();
	const LayoutWorkStats start = layout_work();
	// A cell that gets taller: its row grows, and the cells of the row are placed again by their vertical alignment.
	view->get_element_by_id("d12_7")->set_text_content("a\nb\nc\nd");
	view->update_now();
	const TableRun r = table_delta(start);
	MESSAGE("702 one edit of 30x20: ", r.laid_out, " cells laid out, ", r.kept, " kept, ", r.measured, " asked their widths, ", r.visits, " cell visits for the rows, ", r.builds, " grids built, ", r.computes, " widths worked out");
	CHECK_MESSAGE(r.laid_out <= 4, "cells laid out for one edit: ", r.laid_out);
	CHECK_MESSAGE(r.visits <= 600 * 2, "cell visits finding the row heights: ", r.visits);
	HtmlView *fresh = make_view(TABLE_CSS, table_page(30, 20, false, "a\nb\nc\nd", 12, 7));
	fresh->update_now();
	CHECK_MESSAGE(view->dump_layout().hash() == fresh->dump_layout().hash(), "the edited table is laid out as a fresh one is");
	// And back: the row gets shorter again and every cell of it is moved back.
	view->get_element_by_id("d12_7")->set_text_content("r12 c7");
	view->update_now();
	HtmlView *original = make_view(TABLE_CSS, table_page(30, 20, false));
	original->update_now();
	CHECK_MESSAGE(view->dump_layout().hash() == original->dump_layout().hash(), "the table edited back is laid out as the original");
	memdelete(view);
	memdelete(fresh);
	memdelete(original);
}

TEST_CASE("[HtmlUI][TableWork] a cell that does not change width keeps its place when another row changes") {
	HtmlView *view = make_view(TABLE_CSS, table_page(30, 20, false));
	view->update_now();
	// A short text in a cell of the first column that is as wide as the others: no column changes width.
	const LayoutWorkStats start = layout_work();
	view->get_element_by_id("d3_2")->set_text_content("r3 c9 plus");
	view->update_now();
	const TableRun r = table_delta(start);
	MESSAGE("702 edit with no row change: ", r.laid_out, " cells laid out, ", r.kept, " kept");
	CHECK_MESSAGE(r.laid_out <= 4, "cells laid out for one edit: ", r.laid_out);
	HtmlView *fresh = make_view(TABLE_CSS, table_page(30, 20, false, "r3 c9 plus", 3, 2));
	fresh->update_now();
	CHECK(view->dump_layout().hash() == fresh->dump_layout().hash());
	memdelete(view);
	memdelete(fresh);
}

// Random edits of a table with every kind of cell in it (vertical alignment, a row span, a positioned box in a cell, a percentage height): after each
// edit the table is what a fresh layout of the same page gives. The cells answer from the layout cache, and the table moves what is in them.
struct RandomTable {
	Vector<String> texts;
	int rows = 8;
	int cols = 5;
	String page() const {
		String h = "<!DOCTYPE html><table id='t' class='t' style='height:500px'>";
		for (int r = 0; r < rows; r++) {
			h += "<tr>";
			for (int c = 0; c < cols; c++) {
				const int i = r * cols + c;
				String attrs = vformat("class='v%d'", (r + c) % 4);
				String inner = vformat("<div id='d%d'>%s</div>", i, texts[i]);
				if (r == 2 && c == 1) {
					attrs += " rowspan='2'";
				} else if (r == 3 && c == 1) {
					continue;
				}
				if (r == 1 && c == 2) {
					attrs += " style='position:relative'";
					inner += "<div style='position:absolute;right:0;bottom:0'>abs</div>";
				}
				if (r == 4 && c == 3) {
					attrs += " style='height:50%'";
					inner = vformat("<div id='d%d' style='height:50%%;background:#ccc'>%s</div>", i, texts[i]);
				}
				h += vformat("<td %s>%s</td>", attrs, inner);
			}
			h += "</tr>";
		}
		return h + "</table>";
	}
};

TEST_CASE("[HtmlUI][TableWork] random edits of a table with every kind of cell give what a fresh layout gives") {
	RandomTable rt;
	for (int i = 0; i < rt.rows * rt.cols; i++) {
		rt.texts.push_back(vformat("cell %d", i));
	}
	HtmlView *view = make_view(TABLE_CSS, rt.page());
	view->update_now();
	uint32_t seed = 12345;
	auto next = [&seed]() {
		seed = seed * 1664525u + 1013904223u;
		return (seed >> 8) & 0xffff;
	};
	int bad = 0;
	for (int step = 0; step < 40; step++) {
		const int i = next() % (rt.rows * rt.cols);
		const int r = i / rt.cols;
		const int c = i % rt.cols;
		if (r == 3 && c == 1) {
			continue; // covered by the row span
		}
		const int lines = 1 + next() % 4;
		String t = vformat("c%d", i);
		for (int l = 1; l < lines; l++) {
			t += "\nline";
		}
		if (next() % 3 == 0) {
			t += " and some more words to widen it";
		}
		rt.texts.write[i] = t;
		view->get_element_by_id(vformat("d%d", i))->set_text_content(t);
		view->update_now();
		HtmlView *fresh = make_view(TABLE_CSS, rt.page());
		fresh->update_now();
		if (view->dump_layout().hash() != fresh->dump_layout().hash()) {
			bad++;
		}
		memdelete(fresh);
	}
	CHECK_MESSAGE(bad == 0, bad, " of 40 edits gave another layout than a fresh one");
	memdelete(view);
}

// Task 702 (GRID-12): a fixed table sizes its columns from the styles alone.
TEST_CASE("[HtmlUI][TableWork] a table-layout: fixed table does not measure the content of its cells") {
	const LayoutWorkStats start = layout_work();
	HtmlView *view = make_view(TABLE_CSS, table_page(30, 20, true));
	view->update_now();
	const TableRun r = table_delta(start);
	MESSAGE("702 fixed 30x20: ", r.measured, " cells measured, ", r.computes, " widths worked out");
	CHECK_MESSAGE(r.measured == 0, "cells measured: ", r.measured);
	CHECK_MESSAGE(r.computes < 100, "widths worked out: ", r.computes);
	// The columns are the same width: the table is 3000 px wide.
	const Rect2 t = view->get_element_by_id("t")->get_bounding_rect();
	CHECK(Math::abs(t.size.x - 3000.0f) < 0.5f);
	// Control: the same table in the automatic layout does ask its cells.
	const LayoutWorkStats start_auto = layout_work();
	HtmlView *autov = make_view(TABLE_CSS, table_page(30, 20, false));
	autov->update_now();
	CHECK(table_delta(start_auto).measured >= 600);
	memdelete(view);
	memdelete(autov);
}

} // namespace TestHtmlUITableGridWork
