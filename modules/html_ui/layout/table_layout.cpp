/**************************************************************************/
/*  table_layout.cpp                                                      */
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

#include "layout_internal.h"
#include "layout_work_stats.h"

// Table layout (CSS 2 section 17). The box tree (box_tree.cpp) already holds the anonymous rows and cells of section 17.2.1:
// a table box has captions, column groups, columns, row groups and rows as children, a row group has rows, a row has cells.
//
// The grid is rebuilt from the box tree on every call (cheap next to laying out the cells' content). Column widths follow
// Blink's guess-based distribution (minimum, percentage, specified and maximum guesses, in that order) for the automatic
// algorithm and CSS 2 section 17.5.2.1 for `table-layout: fixed`. Rows take the tallest cell, with baseline alignment. The
// collapsing border model resolves every grid line to the widest border of the cells on it (hidden wins, sharing half to
// each side), which is the part of CSS 2 section 17.6.2.1 that decides geometry; colours and styles stay each cell's own.
//
// Known gaps: a caption sits inside the table's border box, so the table's own border and background are painted around the
// caption as well; row and column borders and backgrounds take no part in border collapsing; `visibility: collapse` rows and
// columns are laid out as normal.

namespace HtmlUI {

namespace {

struct TCell {
	BoxId box = INVALID_BOX;
	int row = 0;
	int col = 0;
	int colspan = 1;
	int rowspan = 1;
	float min_w = 0.0f; // border box
	float max_w = 0.0f;
	float fixed_w = -1.0f; // border box of a specified `width`, -1 = auto
	float pct = -1.0f;
	float natural_h = 0.0f; // the border box height laid out at the column width
	float content_h = 0.0f; // the border box height its content needs, a specified height aside: what vertical-align places in the row
	bool fixed_h = false; // a specified `height` in px: the row it is in is not given the table's extra height
	bool kept = false; // the cell answered from the layout cache (Box::cell_dy is what the table moved its content by)
	float baseline = NAN; // from the border box top
};

struct TRow {
	BoxId box = INVALID_BOX;
	BoxId group = INVALID_BOX; // INVALID_BOX for loose rows
	float height = 0.0f;
	float y = 0.0f;
	float baseline = 0.0f; // of the baseline-aligned cells, from the row top
	bool has_baseline_cells = false;
	bool fixed_h = false; // the row or one of its cells has a `height` in px
	float pct_h = -1.0f; // the row's `height` in percent, -1 for none
};

struct TCol {
	float min_w = 0.0f;
	float max_w = 0.0f;
	float fixed_w = -1.0f;
	float pct = -1.0f;
	float x = 0.0f;
	float w = 0.0f;
};

struct TGroupInfo {
	BoxId box = INVALID_BOX;
	int first_row = 0;
	int last_row = -1;
};

struct TColBox {
	BoxId box = INVALID_BOX;
	BoxId group = INVALID_BOX; // the colgroup box when the column belongs to one
	int col = 0;
	int span = 1;
};

struct Grid {
	LocalVector<TRow> rows;
	LocalVector<TCell> cells;
	LocalVector<TCol> cols;
	LocalVector<TGroupInfo> groups;
	LocalVector<TColBox> col_boxes;
	LocalVector<BoxId> colgroup_boxes;
	LocalVector<BoxId> cap_top;
	LocalVector<BoxId> cap_bottom;
	int ncols = 0;
};

const int MAX_SPAN = 1000;

int attr_int(const Dom &p_dom, NodeId p_node, const StringName &p_name, int p_default, int p_min, int p_max) {
	if (p_node == INVALID_NODE || !p_dom.is_alive(p_node)) {
		return p_default;
	}
	const String *v = p_dom.get_attribute(p_node, p_name);
	if (!v || !v->strip_edges().is_valid_int()) {
		return p_default;
	}
	return CLAMP(v->strip_edges().to_int(), p_min, p_max);
}

bool is_cell_element(const Dom &p_dom, const Box &p_box) {
	if (p_box.anonymous || p_box.node == INVALID_NODE || p_box.pseudo != PSEUDO_ELEMENT_NONE || !p_dom.is_alive(p_box.node)) {
		return false;
	}
	const StringName &t = p_dom.get(p_box.node).tag;
	return t == SNAME("td") || t == SNAME("th");
}

float border_px(float p_w) {
	return p_w > 0.0f ? MAX(1.0f, Math::floor(p_w)) : 0.0f;
}

// The border box width of the style's border and padding on both sides, as intrinsic_border_width() counts it.
float style_bp_h(const ComputedStyle &p_s) {
	return border_px(p_s.border_width[1]) + border_px(p_s.border_width[3]) + MAX(0.0f, resolve_len(p_s.padding[1], -1.0f)) + MAX(0.0f, resolve_len(p_s.padding[3], -1.0f));
}

float style_border_h(const ComputedStyle &p_s) {
	return border_px(p_s.border_width[1]) + border_px(p_s.border_width[3]);
}

void build_grid(FlowCtx &p_ctx, BoxId p_table, Grid &r_grid) {
	layout_work().table_grid_builds++;
	const Dom &dom = p_ctx.dom;
	// Row sources in document order; thead rows first and tfoot rows last (CSS 2 section 17.2).
	struct RowSrc {
		BoxId row;
		int group; // index in the group list or -1
	};
	LocalVector<RowSrc> header_rows, body_rows, footer_rows;
	LocalVector<TGroupInfo> header_groups, body_groups, footer_groups;
	int loose_group = -1; // the open implicit group of loose rows, as an index in body_groups
	for (BoxId c = p_ctx.b(p_table).first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
		const Box &cb = p_ctx.b(c);
		if (!cb.style || cb.type == BOX_TEXT) {
			continue;
		}
		const Display d = cb.style->display;
		switch (d) {
			case DISPLAY_TABLE_CAPTION:
				(cb.style->caption_bottom ? r_grid.cap_bottom : r_grid.cap_top).push_back(c);
				break;
			case DISPLAY_TABLE_COLUMN_GROUP: {
				r_grid.colgroup_boxes.push_back(c);
				bool any = false;
				for (BoxId k = cb.first_child; k != INVALID_BOX; k = p_ctx.b(k).next_sibling) {
					const Box &kb = p_ctx.b(k);
					if (kb.style && kb.style->display == DISPLAY_TABLE_COLUMN) {
						TColBox cbx;
						cbx.box = k;
						cbx.group = c;
						cbx.span = attr_int(dom, kb.node, SNAME("span"), 1, 1, MAX_SPAN);
						r_grid.col_boxes.push_back(cbx);
						any = true;
					}
				}
				if (!any) {
					TColBox cbx;
					cbx.box = INVALID_BOX;
					cbx.group = c;
					cbx.span = attr_int(dom, cb.node, SNAME("span"), 1, 1, MAX_SPAN);
					r_grid.col_boxes.push_back(cbx);
				}
				loose_group = -1;
			} break;
			case DISPLAY_TABLE_COLUMN: {
				TColBox cbx;
				cbx.box = c;
				cbx.span = attr_int(dom, cb.node, SNAME("span"), 1, 1, MAX_SPAN);
				r_grid.col_boxes.push_back(cbx);
			} break;
			case DISPLAY_TABLE_ROW_GROUP:
			case DISPLAY_TABLE_HEADER_GROUP:
			case DISPLAY_TABLE_FOOTER_GROUP: {
				LocalVector<RowSrc> &rows_dst = d == DISPLAY_TABLE_HEADER_GROUP ? header_rows : (d == DISPLAY_TABLE_FOOTER_GROUP ? footer_rows : body_rows);
				LocalVector<TGroupInfo> &groups_dst = d == DISPLAY_TABLE_HEADER_GROUP ? header_groups : (d == DISPLAY_TABLE_FOOTER_GROUP ? footer_groups : body_groups);
				TGroupInfo gi;
				gi.box = c;
				gi.first_row = rows_dst.size();
				groups_dst.push_back(gi);
				const int gidx = groups_dst.size() - 1;
				for (BoxId r = cb.first_child; r != INVALID_BOX; r = p_ctx.b(r).next_sibling) {
					if (p_ctx.b(r).style && p_ctx.b(r).style->display == DISPLAY_TABLE_ROW) {
						rows_dst.push_back({ r, gidx });
					}
				}
				groups_dst[gidx].last_row = (int)rows_dst.size() - 1;
				loose_group = -1;
			} break;
			case DISPLAY_TABLE_ROW: {
				if (loose_group < 0) {
					TGroupInfo gi;
					gi.box = INVALID_BOX;
					gi.first_row = body_rows.size();
					body_groups.push_back(gi);
					loose_group = body_groups.size() - 1;
				}
				body_rows.push_back({ c, loose_group });
				body_groups[loose_group].last_row = (int)body_rows.size() - 1;
			} break;
			default:
				break;
		}
	}
	// Merge: header, body, footer; group row ranges become global.
	LocalVector<RowSrc> all_rows;
	auto append = [&](LocalVector<RowSrc> &p_rows, LocalVector<TGroupInfo> &p_groups) {
		const int row_base = all_rows.size();
		const int group_base = r_grid.groups.size();
		for (const TGroupInfo &g : p_groups) {
			TGroupInfo ng = g;
			ng.first_row += row_base;
			ng.last_row += row_base;
			r_grid.groups.push_back(ng);
		}
		for (const RowSrc &rs : p_rows) {
			all_rows.push_back({ rs.row, rs.group + group_base });
		}
	};
	append(header_rows, header_groups);
	append(body_rows, body_groups);
	append(footer_rows, footer_groups);

	// Slot assignment (HTML section 4.9.12.1, simplified): a cell takes the first free columns of its row.
	LocalVector<LocalVector<uint8_t>> occupied;
	occupied.resize(all_rows.size());
	int ncols = 0;
	for (int ri = 0; ri < (int)all_rows.size(); ri++) {
		TRow row;
		row.box = all_rows[ri].row;
		const TGroupInfo &grp = r_grid.groups[all_rows[ri].group];
		row.group = grp.box;
		r_grid.rows.push_back(row);
		int col = 0;
		for (BoxId c = p_ctx.b(row.box).first_child; c != INVALID_BOX; c = p_ctx.b(c).next_sibling) {
			const Box &cb = p_ctx.b(c);
			if (!cb.style || cb.type == BOX_TEXT || cb.style->display != DISPLAY_TABLE_CELL) {
				continue;
			}
			while (col < MAX_SPAN && (int)occupied[ri].size() > col && occupied[ri][col]) {
				col++;
			}
			// A row of cells that each span 1000 columns made 1000 x its cell count columns. The table has at most MAX_SPAN columns
			// (Chrome's kMaxColumns): a cell that starts past the last one stacks on it, and a span stops at it.
			col = MIN(col, MAX_SPAN - 1);
			TCell cell;
			cell.box = c;
			cell.row = ri;
			cell.col = col;
			if (is_cell_element(dom, cb)) {
				cell.colspan = MIN(attr_int(dom, cb.node, SNAME("colspan"), 1, 1, MAX_SPAN), MAX_SPAN - col);
				const int rs = attr_int(dom, cb.node, SNAME("rowspan"), 1, 0, 65534);
				const int to_group_end = grp.last_row - ri + 1;
				cell.rowspan = rs == 0 ? to_group_end : MIN(rs, to_group_end);
			}
			// (What this row's own cells take is passed by `col`: only the rows below are marked.)
			for (int rr = ri + 1; rr < ri + cell.rowspan; rr++) {
				LocalVector<uint8_t> &occ = occupied[rr];
				while ((int)occ.size() < col + cell.colspan) {
					occ.push_back(0);
				}
				for (int cc = col; cc < col + cell.colspan; cc++) {
					occ[cc] = 1;
				}
			}
			ncols = MAX(ncols, col + cell.colspan);
			col += cell.colspan;
			r_grid.cells.push_back(cell);
		}
	}
	int declared = 0;
	for (TColBox &cbx : r_grid.col_boxes) {
		cbx.col = declared;
		declared += cbx.span;
	}
	ncols = MAX(ncols, MIN(declared, MAX_SPAN));
	r_grid.ncols = ncols;
	r_grid.cols.resize(ncols);
	for (int i = 0; i < ncols; i++) {
		r_grid.cols[i] = TCol();
	}
	// Column widths from <col> elements (a fixed or percentage `width` on the column).
	for (const TColBox &cbx : r_grid.col_boxes) {
		const ComputedStyle *cs = cbx.box != INVALID_BOX ? p_ctx.b(cbx.box).style : p_ctx.b(cbx.group).style;
		for (int k = 0; k < cbx.span && cbx.col + k < ncols; k++) {
			TCol &col = r_grid.cols[cbx.col + k];
			if (cs->width.kind == Length::FIXED && !cs->width.has_percent()) {
				col.fixed_w = MAX(col.fixed_w, cs->width.px);
			} else if (cs->width.kind == Length::FIXED && cs->width.has_percent() && !cs->width.calc.is_valid()) {
				col.pct = MAX(col.pct, cs->width.percent);
			}
		}
	}
}

// ---- Collapsed borders ----

// A border segment: width, or -1 for `hidden` (which wins over everything).
float edge_width(const ComputedStyle &p_s, int p_side) {
	if (p_s.border_style[p_side] == BORDER_HIDDEN) {
		return -1.0f;
	}
	if (p_s.border_style[p_side] == BORDER_NONE) {
		return 0.0f;
	}
	return border_px(p_s.border_width[p_side]);
}

void combine_edge(float &r_edge, float p_w) {
	if (r_edge < 0.0f || p_w < 0.0f) {
		r_edge = -1.0f;
	} else {
		r_edge = MAX(r_edge, p_w);
	}
}

float edge_value(float p_edge) {
	return p_edge < 0.0f ? 0.0f : p_edge;
}

// The border that paints a grid line segment (CSS 2 17.6.2.1): the widest, then the style by priority, then a cell over the
// table, then the one nearer the top or left (the first offered). `hidden` leaves nobody to paint it.
struct EdgeWinner {
	BoxId box = INVALID_BOX;
	int side = 0;
	float width = 0.0f;
	int rank = 0;
	bool hidden = false;
};

int edge_style_rank(BorderStyle p_style) {
	switch (p_style) {
		case BORDER_DOUBLE:
			return 9;
		case BORDER_SOLID:
			return 8;
		case BORDER_DASHED:
			return 7;
		case BORDER_DOTTED:
			return 6;
		case BORDER_RIDGE:
			return 5;
		case BORDER_OUTSET:
			return 4;
		case BORDER_GROOVE:
			return 3;
		case BORDER_INSET:
			return 2;
		default:
			return 1;
	}
}

void offer_edge(EdgeWinner &r_win, BoxId p_box, int p_side, const ComputedStyle &p_s, bool p_cell) {
	if (p_s.border_style[p_side] == BORDER_HIDDEN) {
		r_win.hidden = true;
		return;
	}
	const float w = edge_width(p_s, p_side);
	if (w <= 0.0f) {
		return;
	}
	const int rank = edge_style_rank(p_s.border_style[p_side]) * 2 + (p_cell ? 1 : 0);
	if (r_win.box == INVALID_BOX || w > r_win.width || (w == r_win.width && rank > r_win.rank)) {
		r_win.box = p_box;
		r_win.side = p_side;
		r_win.width = w;
		r_win.rank = rank;
	}
}

// ---- Column sizing ----

float cell_style_adjust(const Box &p_cell) {
	// The collapsed border replaces the style's: the difference to the width the intrinsic sizes were measured with.
	if (!p_cell.has_border_override) {
		return 0.0f;
	}
	return p_cell.rare().border_override.left + p_cell.rare().border_override.right - style_border_h(*p_cell.style);
}

// The widths the cells ask for: the style's (`width` in px or percent) always, the content's (min-content and max-content, a paragraph
// built for each cell with text) only when p_content: a table-layout: fixed table sizes its columns from the styles and never reads
// the content (task 702).
void measure_cells(FlowCtx &p_ctx, Grid &p_grid, bool p_content = true) {
	for (TCell &c : p_grid.cells) {
		const Box &cb = p_ctx.b(c.box);
		const ComputedStyle &s = *cb.style;
		const float adj = cell_style_adjust(cb);
		if (p_content) {
			layout_work().table_cells_measured++;
			c.min_w = MAX(0.0f, p_ctx.intrinsic_border_width(c.box, INTRINSIC_MIN) + adj);
			c.max_w = MAX(c.min_w, p_ctx.intrinsic_border_width(c.box, INTRINSIC_MAX) + adj);
		} else {
			c.min_w = 0.0f;
			c.max_w = 0.0f;
		}
		c.fixed_w = -1.0f;
		c.pct = -1.0f;
		if (s.width.kind == Length::FIXED && !s.width.has_percent()) {
			const float bp = style_bp_h(s) + adj;
			const float w = s.box_sizing == BOX_SIZING_BORDER_BOX ? MAX(s.width.px, bp) : s.width.px + bp;
			c.fixed_w = w;
			c.max_w = MAX(c.min_w, w);
		} else if (s.width.kind == Length::FIXED && s.width.has_percent() && !s.width.calc.is_valid() && s.width.px == 0.0f) {
			c.pct = s.width.percent;
		}
	}
}

// Column minimum/maximum from the cells: single-column cells first, then each wider cell raises the columns it spans by what
// it still needs (shared in proportion to their maximums).
void compute_column_constraints(Grid &p_grid, float p_spacing_h) {
	for (TCol &col : p_grid.cols) {
		col.min_w = 0.0f;
		col.max_w = 0.0f;
	}
	for (const TCell &c : p_grid.cells) {
		if (c.colspan != 1) {
			continue;
		}
		TCol &col = p_grid.cols[c.col];
		col.min_w = MAX(col.min_w, c.min_w);
		col.max_w = MAX(col.max_w, c.max_w);
		if (c.fixed_w >= 0.0f) {
			col.fixed_w = MAX(col.fixed_w, c.fixed_w);
		}
		if (c.pct >= 0.0f) {
			col.pct = MAX(col.pct, c.pct);
		}
	}
	for (TCol &col : p_grid.cols) {
		if (col.fixed_w >= 0.0f) {
			col.max_w = MAX(col.max_w, col.fixed_w);
		}
		col.max_w = MAX(col.max_w, col.min_w);
	}
	// Spanning cells, narrowest first.
	LocalVector<int> order;
	for (int i = 0; i < (int)p_grid.cells.size(); i++) {
		if (p_grid.cells[i].colspan > 1) {
			order.push_back(i);
		}
	}
	for (int i = 1; i < (int)order.size(); i++) { // insertion sort by colspan, stable
		int k = order[i];
		int j = i - 1;
		while (j >= 0 && p_grid.cells[order[j]].colspan > p_grid.cells[k].colspan) {
			order[j + 1] = order[j];
			j--;
		}
		order[j + 1] = k;
	}
	for (int idx : order) {
		const TCell &c = p_grid.cells[idx];
		const float inner = (c.colspan - 1) * p_spacing_h;
		for (int mode = 0; mode < 2; mode++) {
			const float need = (mode == 0 ? c.min_w : c.max_w) - inner;
			float have = 0.0f;
			float weight_sum = 0.0f;
			for (int k = c.col; k < c.col + c.colspan; k++) {
				have += mode == 0 ? p_grid.cols[k].min_w : p_grid.cols[k].max_w;
				weight_sum += p_grid.cols[k].max_w;
			}
			if (need <= have) {
				continue;
			}
			const float extra = need - have;
			for (int k = c.col; k < c.col + c.colspan; k++) {
				TCol &col = p_grid.cols[k];
				const float share = weight_sum > 0.0f ? col.max_w / weight_sum : 1.0f / c.colspan;
				if (mode == 0) {
					col.min_w += extra * share;
				} else {
					col.max_w += extra * share;
				}
			}
		}
		if (c.pct >= 0.0f) {
			// A spanning percentage is shared equally.
			for (int k = c.col; k < c.col + c.colspan; k++) {
				p_grid.cols[k].pct = MAX(p_grid.cols[k].pct, c.pct / c.colspan);
			}
		}
		for (int k = c.col; k < c.col + c.colspan; k++) {
			p_grid.cols[k].max_w = MAX(p_grid.cols[k].max_w, p_grid.cols[k].min_w);
		}
	}
}

// The automatic table layout algorithm: distributes p_target between the columns' minimum and maximum guesses.
void distribute_auto(Grid &p_grid, float p_target) {
	const int n = p_grid.ncols;
	LocalVector<float> g[4];
	for (int k = 0; k < 4; k++) {
		g[k].resize(n);
	}
	float sums[4] = { 0, 0, 0, 0 };
	for (int i = 0; i < n; i++) {
		const TCol &c = p_grid.cols[i];
		const float pct_w = c.pct >= 0.0f ? MAX(c.min_w, p_target * c.pct / 100.0f) : c.min_w;
		g[0][i] = c.min_w;
		g[1][i] = pct_w;
		g[2][i] = c.pct >= 0.0f ? pct_w : (c.fixed_w >= 0.0f ? MAX(c.min_w, c.fixed_w) : c.min_w);
		g[3][i] = c.pct >= 0.0f ? pct_w : MAX(c.max_w, g[2][i]);
		for (int k = 0; k < 4; k++) {
			sums[k] += g[k][i];
		}
	}
	if (p_target <= sums[0]) {
		for (int i = 0; i < n; i++) {
			p_grid.cols[i].w = g[0][i];
		}
		return;
	}
	if (p_target >= sums[3]) {
		float extra = p_target - sums[3];
		float weight = 0.0f;
		int auto_count = 0;
		for (int i = 0; i < n; i++) {
			const TCol &c = p_grid.cols[i];
			if (c.pct < 0.0f && c.fixed_w < 0.0f) {
				weight += g[3][i];
				auto_count++;
			}
		}
		const bool to_auto = auto_count > 0;
		if (!to_auto) {
			weight = 0.0f;
			auto_count = 0;
			for (int i = 0; i < n; i++) {
				if (p_grid.cols[i].pct < 0.0f) {
					weight += g[3][i];
					auto_count++;
				}
			}
		}
		const bool to_non_pct = !to_auto && auto_count > 0;
		if (!to_auto && !to_non_pct) {
			weight = sums[3];
			auto_count = n;
		}
		for (int i = 0; i < n; i++) {
			const TCol &c = p_grid.cols[i];
			bool gets = to_auto ? (c.pct < 0.0f && c.fixed_w < 0.0f) : (to_non_pct ? c.pct < 0.0f : true);
			float add = 0.0f;
			if (gets) {
				add = weight > 0.0f ? extra * g[3][i] / weight : extra / auto_count;
			}
			p_grid.cols[i].w = g[3][i] + add;
		}
		return;
	}
	int lo = 0;
	while (lo < 2 && p_target >= sums[lo + 1]) {
		lo++;
	}
	const float span = sums[lo + 1] - sums[lo];
	const float t = span > 0.0f ? (p_target - sums[lo]) / span : 0.0f;
	for (int i = 0; i < n; i++) {
		p_grid.cols[i].w = g[lo][i] + (g[lo + 1][i] - g[lo][i]) * t;
	}
}

// table-layout: fixed (CSS 2 section 17.5.2.1): widths from the columns and the first row; the rest is shared equally.
void distribute_fixed(FlowCtx &p_ctx, Grid &p_grid, float p_target, float p_spacing_h) {
	const int n = p_grid.ncols;
	LocalVector<float> spec;
	spec.resize(n);
	for (int i = 0; i < n; i++) {
		spec[i] = p_grid.cols[i].fixed_w;
		if (p_grid.cols[i].pct >= 0.0f && spec[i] < 0.0f) {
			spec[i] = p_target * p_grid.cols[i].pct / 100.0f;
		}
	}
	for (const TCell &c : p_grid.cells) {
		if (c.row != 0) {
			continue;
		}
		const ComputedStyle &s = *p_ctx.b(c.box).style;
		float w = -1.0f;
		if (s.width.kind == Length::FIXED && !s.width.has_percent()) {
			w = c.fixed_w;
		} else if (c.pct >= 0.0f) {
			w = p_target * c.pct / 100.0f;
		}
		if (w < 0.0f) {
			continue;
		}
		w = MAX(0.0f, w - (c.colspan - 1) * p_spacing_h) / c.colspan;
		for (int k = c.col; k < c.col + c.colspan; k++) {
			if (spec[k] < 0.0f) {
				spec[k] = w;
			}
		}
	}
	float used = 0.0f;
	int autos = 0;
	for (int i = 0; i < n; i++) {
		if (spec[i] >= 0.0f) {
			used += spec[i];
		} else {
			autos++;
		}
	}
	const float rest = MAX(0.0f, p_target - used);
	for (int i = 0; i < n; i++) {
		if (spec[i] >= 0.0f) {
			p_grid.cols[i].w = spec[i];
		} else {
			p_grid.cols[i].w = rest / autos;
		}
	}
	if (autos == 0 && used < p_target && used > 0.0f) {
		const float scale = p_target / used;
		for (int i = 0; i < n; i++) {
			p_grid.cols[i].w *= scale;
		}
	}
}

// A cell that spans rows needs `p_desired` of height over its rows; the rows it spans give it what they lack in Blink's order
// (table_layout_utils.cc, DistributeExcessBlockSizeToRows with is_rowspan_distribution): the rows below the first that start a
// spanning cell of their own share it evenly; else the rows with no height set grow in proportion to their height; when the
// rows are all empty the last one takes it; else every row that has a height grows in proportion.
void distribute_rowspan(LocalVector<TRow> &r_rows, const LocalVector<bool> &p_starts_span, int p_first, int p_count, float p_desired, float p_spacing) {
	const int end = MIN(p_first + p_count, (int)r_rows.size());
	if (p_first < 0 || end - p_first < 1) {
		return;
	}
	const int row_count = end - p_first;
	LocalVector<int> originating;
	LocalVector<int> unconstrained_non_empty;
	LocalVector<int> non_empty;
	int empty_count = 0;
	int last_empty = -1;
	float total = 0.0f;
	float unconstrained_total = 0.0f;
	for (int i = p_first; i < end; i++) {
		const TRow &row = r_rows[i];
		total += row.height;
		if (i != p_first && p_starts_span[i]) {
			originating.push_back(i);
		}
		if (row.height == 0.0f) {
			empty_count++;
			last_empty = i;
		} else {
			non_empty.push_back(i);
			// A row with a percentage height is not constrained while the table's height is not known.
			if (!(row.fixed_h && row.pct_h < 0.0f)) {
				unconstrained_non_empty.push_back(i);
				unconstrained_total += row.height;
			}
		}
	}
	float distributable = (p_desired - p_spacing * (row_count - 1)) - total;
	if (distributable <= 0.0f) {
		return;
	}
	if (!originating.is_empty()) {
		const float share = distributable / originating.size();
		float left = distributable;
		for (int i : originating) {
			r_rows[i].height += share;
			left -= share;
		}
		r_rows[originating[originating.size() - 1]].height += left;
		return;
	}
	if (!unconstrained_non_empty.is_empty()) {
		float left = distributable;
		for (int i : unconstrained_non_empty) {
			const float delta = distributable * r_rows[i].height / unconstrained_total;
			r_rows[i].height += delta;
			left -= delta;
		}
		r_rows[unconstrained_non_empty[unconstrained_non_empty.size() - 1]].height += left;
		return;
	}
	if (empty_count == row_count) {
		r_rows[last_empty].height += distributable;
		return;
	}
	if (!non_empty.is_empty()) {
		float left = distributable;
		for (int i : non_empty) {
			const float delta = distributable * r_rows[i].height / total;
			r_rows[i].height += delta;
			left -= delta;
		}
		r_rows[non_empty[non_empty.size() - 1]].height += left;
	}
}

} // namespace

bool FlowCtx::is_table_box(BoxId p_box) {
	const Box &bx = tree.boxes[p_box];
	return bx.type == BOX_BLOCK_CONTAINER && bx.style && (bx.style->display == DISPLAY_TABLE || bx.style->display == DISPLAY_INLINE_TABLE);
}

void FlowCtx::resolve_collapsed_borders(BoxId p_table) {
	Box &tb = b(p_table);
	if (!tb.style->border_collapse) {
		return;
	}
	Grid g;
	build_grid(*this, p_table, g);
	const int nrows = g.rows.size();
	const int ncols = g.ncols;
	if (nrows == 0 || ncols == 0) {
		return;
	}
	// Vertical edges: nrows x (ncols + 1); horizontal edges: (nrows + 1) x ncols.
	LocalVector<float> vedge, hedge;
	vedge.resize(nrows * (ncols + 1));
	hedge.resize((nrows + 1) * ncols);
	for (int i = 0; i < (int)vedge.size(); i++) {
		vedge[i] = 0.0f;
	}
	for (int i = 0; i < (int)hedge.size(); i++) {
		hedge[i] = 0.0f;
	}
	const ComputedStyle &ts = *tb.style;
	LocalVector<EdgeWinner> vwin, hwin; // who paints each segment (paint draws a line once, in full width, from its winner)
	vwin.resize(vedge.size());
	hwin.resize(hedge.size());
	for (int r = 0; r < nrows; r++) {
		combine_edge(vedge[r * (ncols + 1)], edge_width(ts, 3));
		combine_edge(vedge[r * (ncols + 1) + ncols], edge_width(ts, 1));
		offer_edge(vwin[r * (ncols + 1)], p_table, 3, ts, false);
		offer_edge(vwin[r * (ncols + 1) + ncols], p_table, 1, ts, false);
	}
	for (int c = 0; c < ncols; c++) {
		combine_edge(hedge[c], edge_width(ts, 0));
		combine_edge(hedge[nrows * ncols + c], edge_width(ts, 2));
		offer_edge(hwin[c], p_table, 0, ts, false);
		offer_edge(hwin[nrows * ncols + c], p_table, 2, ts, false);
	}
	for (const TCell &cell : g.cells) {
		const ComputedStyle &cs = *b(cell.box).style;
		for (int r = cell.row; r < cell.row + cell.rowspan; r++) {
			combine_edge(vedge[r * (ncols + 1) + cell.col], edge_width(cs, 3));
			combine_edge(vedge[r * (ncols + 1) + cell.col + cell.colspan], edge_width(cs, 1));
			offer_edge(vwin[r * (ncols + 1) + cell.col], cell.box, 3, cs, true);
			offer_edge(vwin[r * (ncols + 1) + cell.col + cell.colspan], cell.box, 1, cs, true);
		}
		for (int c = cell.col; c < cell.col + cell.colspan; c++) {
			combine_edge(hedge[cell.row * ncols + c], edge_width(cs, 0));
			combine_edge(hedge[(cell.row + cell.rowspan) * ncols + c], edge_width(cs, 2));
			offer_edge(hwin[cell.row * ncols + c], cell.box, 0, cs, true);
			offer_edge(hwin[(cell.row + cell.rowspan) * ncols + c], cell.box, 2, cs, true);
		}
	}
	// Blink paints each segment of a grid line as a rectangle of its own (TablePainter::PaintCollapsedBorders), so a dashed line is fitted
	// to each segment and not to the whole side of a cell that spans several. Where lines meet, the stronger one runs through the joint
	// (CompareForPaint) and the other stops half its width short of it.
	CollapsedGrid &cg = tree.collapsed_grids[p_table];
	cg.edges.clear();
	cg.col_lines.resize(ncols + 1);
	cg.row_lines.resize(nrows + 1);
	for (int i = 0; i <= ncols; i++) {
		cg.col_lines[i] = 0.0f;
	}
	for (int i = 0; i <= nrows; i++) {
		cg.row_lines[i] = 0.0f;
	}
	struct EdgeInfo {
		bool horizontal = false;
		int r = -1;
		int c = -1;
		bool exists = false;
		bool paints = false;
		float width = 0.0f;
		int rank = 0;
		BoxId order = INVALID_BOX;
	};
	// Horizontal edge (r, c): the line above row r, over column c. Vertical edge (r, c): row r, the line left of column c.
	auto info = [&](bool p_horizontal, int p_r, int p_c) {
		EdgeInfo e;
		e.horizontal = p_horizontal;
		e.r = p_r;
		e.c = p_c;
		const bool inside = p_horizontal ? (p_r >= 0 && p_r <= nrows && p_c >= 0 && p_c < ncols) : (p_r >= 0 && p_r < nrows && p_c >= 0 && p_c <= ncols);
		if (!inside) {
			return e;
		}
		e.exists = true;
		const EdgeWinner &w = p_horizontal ? hwin[p_r * ncols + p_c] : vwin[p_r * (ncols + 1) + p_c];
		if (w.box != INVALID_BOX && !w.hidden && w.width > 0.0f) {
			e.paints = true;
			e.width = w.width;
			e.rank = edge_style_rank(b(w.box).style->border_style[w.side]);
			e.order = w.box;
		}
		return e;
	};
	// Which edge paints a joint: 1 when the first, -1 when the second, 0 for a tie (CompareForPaint; a box earlier in the tree wins).
	auto compare = [&](const EdgeInfo &p_a, const EdgeInfo &p_b) {
		if (p_a.horizontal == p_b.horizontal && p_a.r == p_b.r && p_a.c == p_b.c) {
			return 0;
		}
		if (p_a.paints && p_b.paints) {
			if (p_a.width != p_b.width) {
				return p_a.width > p_b.width ? 1 : -1;
			}
			if (p_a.rank == p_b.rank) {
				return p_a.order < p_b.order ? 1 : (p_a.order > p_b.order ? -1 : 0);
			}
			return p_a.rank > p_b.rank ? 1 : -1;
		}
		if (!p_a.paints && !p_b.paints) {
			return 0;
		}
		return p_a.paints ? 1 : -1;
	};
	// One end of an edge: the four edges meeting there, collinear before and after it, and across it over and under. For a horizontal
	// edge "before" is left and "over" is above; for a vertical one "before" is the horizontal edge to the left of the joint and "over"
	// the vertical edge above it.
	auto joint = [&](const EdgeInfo &p_edge, bool p_end, float &r_size, bool &r_wins) {
		EdgeInfo before, after, over, under;
		const int r = p_edge.r;
		const int c = p_edge.c;
		if (p_edge.horizontal) {
			const int jc = p_end ? c + 1 : c; // the column line of the joint
			before = info(true, r, jc - 1);
			after = info(true, r, jc);
			over = info(false, r - 1, jc);
			under = info(false, r, jc);
		} else {
			const int jr = p_end ? r + 1 : r; // the row line of the joint
			before = info(true, jr, c - 1);
			after = info(true, jr, c);
			over = info(false, jr - 1, c);
			under = info(false, jr, c);
		}
		const int inline_compare = compare(before, after);
		const int block_compare = compare(over, under);
		const int inline_vs_block = compare(inline_compare == 1 ? before : after, block_compare == 1 ? over : under);
		if (p_edge.horizontal) {
			r_size = block_compare == 1 ? over.width : under.width;
			r_wins = p_end ? (inline_vs_block != -1 && inline_compare != -1) : (inline_vs_block != -1 && inline_compare != 1);
		} else {
			r_size = inline_compare == 1 ? before.width : after.width;
			r_wins = p_end ? (inline_vs_block != 1 && block_compare != -1) : (inline_vs_block != 1 && block_compare != 1);
		}
	};
	for (int r = 0; r <= nrows; r++) {
		for (int pass = 0; pass < 2 * ncols + 1; pass++) {
			// Blink's order: along a row of edges, the vertical edge at each column line and then the horizontal edge over each column.
			const bool horizontal = pass % 2 == 1;
			const int c = pass / 2;
			if (!horizontal && r >= nrows) {
				continue;
			}
			const EdgeInfo e = info(horizontal, r, c);
			if (!e.paints) {
				continue;
			}
			const EdgeWinner &w = horizontal ? hwin[r * ncols + c] : vwin[r * (ncols + 1) + c];
			CollapsedEdge ce;
			ce.box = w.box;
			ce.side = (uint8_t)w.side;
			ce.horizontal = horizontal;
			ce.line = horizontal ? r : c;
			ce.seg = horizontal ? c : r;
			ce.width = e.width;
			float start_size = 0.0f;
			float end_size = 0.0f;
			bool start_wins = false;
			bool end_wins = false;
			joint(e, false, start_size, start_wins);
			joint(e, true, end_size, end_wins);
			ce.start_shift = start_wins ? -start_size / 2.0f : start_size / 2.0f;
			ce.end_shift = end_wins ? end_size / 2.0f : -end_size / 2.0f;
			cg.edges.push_back(ce);
		}
	}
	for (const TCell &cell : g.cells) {
		float l = 0, r = 0, t = 0, bt = 0;
		for (int rr = cell.row; rr < cell.row + cell.rowspan; rr++) {
			l = MAX(l, edge_value(vedge[rr * (ncols + 1) + cell.col]));
			r = MAX(r, edge_value(vedge[rr * (ncols + 1) + cell.col + cell.colspan]));
		}
		for (int c = cell.col; c < cell.col + cell.colspan; c++) {
			t = MAX(t, edge_value(hedge[cell.row * ncols + c]));
			bt = MAX(bt, edge_value(hedge[(cell.row + cell.rowspan) * ncols + c]));
		}
		Box &cb = b(cell.box);
		cb.rare_mut().border_override.left = l / 2.0f;
		cb.rare_mut().border_override.right = r / 2.0f;
		cb.rare_mut().border_override.top = t / 2.0f;
		cb.rare_mut().border_override.bottom = bt / 2.0f;
		cb.has_border_override = true;
	}
	float tl = 0, tr = 0, tt = 0, tbm = 0;
	for (int r = 0; r < nrows; r++) {
		tl = MAX(tl, edge_value(vedge[r * (ncols + 1)]));
		tr = MAX(tr, edge_value(vedge[r * (ncols + 1) + ncols]));
	}
	for (int c = 0; c < ncols; c++) {
		tt = MAX(tt, edge_value(hedge[c]));
		tbm = MAX(tbm, edge_value(hedge[nrows * ncols + c]));
	}
	Box &tb2 = b(p_table);
	tb2.rare_mut().border_override.left = tl / 2.0f;
	tb2.rare_mut().border_override.right = tr / 2.0f;
	tb2.rare_mut().border_override.top = tt / 2.0f;
	tb2.rare_mut().border_override.bottom = tbm / 2.0f;
	tb2.has_border_override = true;
}

float FlowCtx::table_intrinsic_width(BoxId p_table, IntrinsicMode p_mode, float &r_other) {
	layout_work().table_grids++;
	const ComputedStyle &s = st(p_table);
	const Box &tb = b(p_table);
	Grid g;
	build_grid(*this, p_table, g);
	const float sp = s.border_collapse ? 0.0f : s.border_spacing_h;
	const int n = g.ncols;
	float bp = s.border_collapse ? 0.0f : MAX(0.0f, resolve_len(s.padding[1], -1.0f)) + MAX(0.0f, resolve_len(s.padding[3], -1.0f)); // the padding of a collapsed-borders table does not apply
	bp += tb.has_border_override ? tb.rare().border_override.left + tb.rare().border_override.right : style_border_h(s);
	const bool fixed_table = s.table_layout_fixed && s.width.kind == Length::FIXED;
	measure_cells(*this, g, !fixed_table);
	compute_column_constraints(g, sp);
	if (fixed_table) {
		// The columns come from the styles alone; only the max-content width of a table with percentage columns reads what is in the cells
		// (the table must be wide enough for the share each of them is given).
		bool any_pct = false;
		for (const TCol &c : g.cols) {
			any_pct = any_pct || c.pct > 0.0f;
		}
		if (any_pct) {
			measure_cells(*this, g, true);
			compute_column_constraints(g, sp);
		}
	}
	float min_sum = 0.0f, max_sum = 0.0f;
	for (const TCol &c : g.cols) {
		min_sum += c.min_w;
		max_sum += c.max_w;
	}
	float result_min = 0.0f, result_max = 0.0f;
	const float spacing_total = n > 0 ? (n + 1) * sp : 0.0f;
	if (s.table_layout_fixed && s.width.kind == Length::FIXED) {
		// Fixed layout sizes from the specified columns only.
		float fixed_sum = 0.0f;
		for (const TCol &c : g.cols) {
			fixed_sum += MAX(0.0f, c.fixed_w);
		}
		for (const TCell &c : g.cells) {
			if (c.row == 0 && c.fixed_w >= 0.0f && g.cols[c.col].fixed_w < 0.0f) {
				fixed_sum += c.fixed_w;
			}
		}
		min_sum = fixed_sum;
		max_sum = fixed_sum;
	}
	// Both widths come from the one grid (task 700): the box keeps the one that was not asked for.
	result_min = min_sum + spacing_total + bp;
	{
		// Percentage columns need the table wide enough that their share of it covers their content.
		float pct_total = 0.0f;
		float non_pct_max = 0.0f;
		float need = 0.0f;
		for (const TCol &c : g.cols) {
			if (c.pct > 0.0f) {
				pct_total += c.pct;
				need = MAX(need, c.max_w * 100.0f / c.pct);
			} else {
				non_pct_max += c.max_w;
			}
		}
		float grid_max = max_sum;
		if (pct_total > 0.0f) {
			grid_max = pct_total >= 100.0f ? MAX(need, max_sum) : MAX(need, non_pct_max * 100.0f / (100.0f - pct_total));
		}
		result_max = MAX(grid_max, min_sum) + spacing_total + bp;
	}
	// Captions only add to the minimum: they wrap to the table's width.
	for (int pass = 0; pass < 2; pass++) {
		const LocalVector<BoxId> &caps = pass == 0 ? g.cap_top : g.cap_bottom;
		for (BoxId cap : caps) {
			const float cw = intrinsic_contribution(cap, INTRINSIC_MIN, -1.0f);
			result_min = MAX(result_min, cw);
			result_max = MAX(result_max, cw);
		}
	}
	r_other = p_mode == INTRINSIC_MIN ? result_max : result_min;
	return p_mode == INTRINSIC_MIN ? result_min : result_max;
}

// Whether any box under a table cell has a height, min-height or max-height in percent: those resolve against the cell once the row
// has given it its final height, which only a second layout at that height reaches. A nested table's cells do the same for their
// own content, so the walk stops at them (the nested table box itself still counts).
static bool has_percent_height_below(FlowCtx &p_ctx, BoxId p_cell) {
	LocalVector<BoxId> todo;
	todo.push_back(p_cell);
	for (uint32_t i = 0; i < todo.size(); i++) {
		for (BoxId k = p_ctx.b(todo[i]).first_child; k != INVALID_BOX; k = p_ctx.b(k).next_sibling) {
			const Box &kb = p_ctx.b(k);
			if (kb.type == BOX_TEXT || !kb.style) {
				continue;
			}
			const ComputedStyle &ks = *kb.style;
			if (ks.height.has_percent() || ks.min_height.has_percent() || ks.max_height.has_percent()) {
				return true;
			}
			if (ks.display != DISPLAY_TABLE_CELL) {
				todo.push_back(k);
			}
		}
	}
	return false;
}

float FlowCtx::layout_table(BoxId p_table, float p_min_height) {
	const ComputedStyle &s = st(p_table);
	// The table does not place its out-of-flow children: they sit wherever a new box sits and move with the table. One laid out
	// again must start there too, or it would move by the table's offset once more.
	{
		LocalVector<BoxId> parts;
		parts.push_back(p_table);
		for (uint32_t i = 0; i < parts.size(); i++) {
			for (BoxId c = b(parts[i]).first_child; c != INVALID_BOX; c = b(c).next_sibling) {
				const Box &cb = b(c);
				if (is_out_of_flow(c)) {
					b(c).border_rect = Rect2();
				} else if (cb.style && cb.type != BOX_TEXT && (cb.style->display == DISPLAY_TABLE_ROW_GROUP || cb.style->display == DISPLAY_TABLE_HEADER_GROUP || cb.style->display == DISPLAY_TABLE_FOOTER_GROUP || cb.style->display == DISPLAY_TABLE_ROW)) {
					parts.push_back(c);
				}
			}
		}
	}
	Grid g;
	build_grid(*this, p_table, g);
	Box &tb = b(p_table);
	const bool collapsed = s.border_collapse;
	const float sp_h = collapsed ? 0.0f : s.border_spacing_h;
	const float sp_v = collapsed ? 0.0f : s.border_spacing_v;
	const float border_w = tb.border_rect.size.x;
	const int n = g.ncols;
	const int nrows = g.rows.size();
	const float inner_l = tb.border.left + tb.padding.left;
	const float inner_w = MAX(0.0f, border_w - tb.border.left - tb.border.right - tb.padding.left - tb.padding.right);

	// ---- Columns.
	const bool fixed_layout = s.table_layout_fixed && s.width.kind == Length::FIXED;
	measure_cells(*this, g, !fixed_layout);
	compute_column_constraints(g, sp_h);
	const float target = MAX(0.0f, inner_w - (n > 0 ? (n + 1) * sp_h : 0.0f));
	if (n > 0) {
		if (fixed_layout) {
			distribute_fixed(*this, g, target, sp_h);
		} else {
			distribute_auto(g, target);
		}
	}
	// Blink's columns are LayoutUnits (1/64 px): each loses what is below that and the last takes what that leaves over, so the columns
	// still add up to the table's inner width (a 97.3% wide table of three 33.3% columns ends where the table does).
	float raw_sum = 0.0f;
	for (const TCol &c : g.cols) {
		raw_sum += c.w;
	}
	float floored_sum = 0.0f;
	for (TCol &c : g.cols) {
		c.w = floor_lu(c.w);
		floored_sum += c.w;
	}
	if (n > 0 && Math::abs(raw_sum - target) < 0.01f && target - floored_sum > 0.0f) {
		g.cols[n - 1].w += target - floored_sum;
	}
	float x = inner_l + sp_h;
	for (TCol &c : g.cols) {
		c.x = x;
		x += c.w + sp_h;
	}
	const float grid_w = n > 0 ? x - sp_h - (inner_l + sp_h) : 0.0f; // the columns and the spacing between them

	// ---- Captions above the grid.
	float cap_top_h = 0.0f;
	auto layout_caption = [&](BoxId cap, float y) {
		Box &cb = b(cap);
		cb.border_rect = Rect2();
		AvailableSpace sp;
		sp.width = border_w;
		eng.layout_box(cap, sp, border_w, -1.0f);
		Box &cb2 = b(cap);
		eng.move_box(cap, Vector2(cb2.margin.left, y + cb2.margin.top));
		return cb2.border_rect.size.y + cb2.margin.top + cb2.margin.bottom;
	};
	for (BoxId cap : g.cap_top) {
		cap_top_h += layout_caption(cap, cap_top_h);
	}

	// ---- Cells at their column widths.
	for (TCell &c : g.cells) {
		float w = (c.colspan - 1) * sp_h;
		for (int k = c.col; k < c.col + c.colspan; k++) {
			w += g.cols[k].w;
		}
		Box &cb = b(c.box);
		if (!cb.cache_cur.valid) {
			cb.border_rect = Rect2(); // (a cell that may answer from the layout cache stays where it is: nothing moves it there and back)
		}
		cb.forced_width = -1.0f;
		AvailableSpace sp;
		sp.width = w;
		sp.forced_width = snap_lu(w);
		// A cell whose inputs did not change answers from the layout cache (task 702): its content is as the table left it (moved by
		// Box::cell_dy), and the placement below moves it by what is different now.
		const int64_t cells_before = layout_work().table_cells_laid_out;
		eng.table_cell_cache = true;
		eng.layout_box(c.box, sp, inner_w, -1.0f);
		eng.table_cell_cache = false;
		c.kept = layout_work().table_cells_laid_out == cells_before;
		Box &cb2 = b(c.box);
		c.natural_h = cb2.border_rect.size.y;
		c.content_h = MAX(0.0f, cb2.content_height) + cb2.border.top + cb2.border.bottom + cb2.padding.top + cb2.padding.bottom;
		c.baseline = cb2.first_baseline;
		const Length &ch = st(c.box).height;
		c.fixed_h = ch.kind == Length::FIXED && !ch.has_percent();
	}

	// ---- Row heights: one pass over the cells (each is looked at once, not once for each row), then one over the rows.
	{
		struct RowAcc {
			float h = 0.0f;
			float asc = 0.0f;
			float desc = 0.0f;
			bool any_baseline = false;
			bool fixed_h = false;
		};
		LocalVector<RowAcc> acc;
		acc.resize(nrows);
		for (const TCell &c : g.cells) {
			layout_work().table_row_cell_visits++;
			if (c.rowspan != 1 || c.row < 0 || c.row >= nrows) {
				continue;
			}
			RowAcc &a = acc[c.row];
			a.fixed_h = a.fixed_h || c.fixed_h;
			const VerticalAlign::Kind va = b(c.box).frag_top ? VerticalAlign::TOP : st(c.box).vertical_align.kind;
			const bool by_baseline = va != VerticalAlign::TOP && va != VerticalAlign::MIDDLE && va != VerticalAlign::BOTTOM;
			if (by_baseline) {
				const float bl = Math::is_nan(c.baseline) ? 0.0f : c.baseline - b(c.box).border_rect.position.y;
				a.asc = MAX(a.asc, bl);
				a.desc = MAX(a.desc, c.natural_h - bl);
				a.any_baseline = true;
			} else {
				a.h = MAX(a.h, c.natural_h);
			}
		}
		for (int ri = 0; ri < nrows; ri++) {
			TRow &row = g.rows[ri];
			const ComputedStyle &rs = st(row.box);
			float h = 0.0f;
			if (rs.height.kind == Length::FIXED && !rs.height.has_percent()) {
				h = rs.height.px;
				row.fixed_h = true;
			} else if (rs.height.kind == Length::FIXED && rs.height.percent > 0.0f && !rs.height.calc.is_valid()) {
				row.pct_h = rs.height.percent;
			}
			const RowAcc &a = acc[ri];
			row.fixed_h = row.fixed_h || a.fixed_h;
			h = MAX(h, a.h);
			if (a.any_baseline) {
				h = MAX(h, a.asc + a.desc);
			}
			row.baseline = a.asc;
			row.has_baseline_cells = a.any_baseline;
			row.height = h;
		}
	}
	// Cells that span rows add what the rows below them lack, as Blink's DistributeRowspanCellToRows() does: the cells in the order
	// of CompareRowspanCellsInHeightDistributionOrder (an enclosed cell first, the lower start row first), each one growing rows.
	{
		LocalVector<int> order;
		for (uint32_t i = 0; i < g.cells.size(); i++) {
			if (g.cells[i].rowspan > 1) {
				order.push_back((int)i);
			}
		}
		auto before = [&](const TCell &p_a, const TCell &p_b) {
			auto enclosed = [](const TCell &p_c1, const TCell &p_c2) {
				return p_c1.row >= p_c2.row && p_c1.row + p_c1.rowspan <= p_c2.row + p_c2.rowspan;
			};
			if (p_a.row == p_b.row && p_a.rowspan == p_b.rowspan) {
				return p_a.natural_h > p_b.natural_h; // the bigger cell first
			}
			if (enclosed(p_a, p_b)) {
				return true;
			}
			if (enclosed(p_b, p_a)) {
				return false;
			}
			return p_a.row < p_b.row;
		};
		// A stable insertion sort: the cells that span rows are few.
		for (uint32_t i = 1; i < order.size(); i++) {
			const int moving = order[i];
			int j = (int)i - 1;
			while (j >= 0 && before(g.cells[moving], g.cells[order[j]])) {
				order[j + 1] = order[j];
				j--;
			}
			order[j + 1] = moving;
		}
		LocalVector<bool> starts_span;
		starts_span.resize(nrows);
		for (int ri = 0; ri < nrows; ri++) {
			starts_span[ri] = false;
		}
		for (const TCell &c : g.cells) {
			if (c.rowspan > 1 && c.row >= 0 && c.row < nrows) {
				starts_span[c.row] = true;
			}
		}
		for (int idx : order) {
			distribute_rowspan(g.rows, starts_span, g.cells[idx].row, g.cells[idx].rowspan, g.cells[idx].natural_h, sp_v);
		}
	}
	float rows_h = 0.0f;
	for (TRow &row : g.rows) {
		row.height = snap_lu(row.height);
		rows_h += row.height;
	}
	// Captions below the grid are measured now and moved into place once the grid's height is known.
	float cap_bottom_h = 0.0f;
	LocalVector<float> cap_bottom_heights;
	for (BoxId cap : g.cap_bottom) {
		const float ch = layout_caption(cap, 0.0f);
		cap_bottom_heights.push_back(ch);
		cap_bottom_h += ch;
	}
	float grid_h = nrows > 0 ? rows_h + (nrows + 1) * sp_v : 2.0f * sp_v;
	if (nrows == 0 && n == 0) {
		grid_h = 0.0f;
	}
	// Height asked for by the table itself (Blink): rows with a percentage height grow towards it first, then the rows without a
	// fixed height share what is left in proportion to their heights, and only when there are none do the fixed ones.
	if (p_min_height >= 0.0f && nrows > 0) {
		const float total = cap_top_h + cap_bottom_h + grid_h;
		if (p_min_height > total) {
			float extra = p_min_height - total;
			const float grid_target = MAX(0.0f, p_min_height - cap_top_h - cap_bottom_h - (nrows + 1) * sp_v);
			float want_total = 0.0f;
			LocalVector<float> want;
			want.resize(nrows);
			for (int ri = 0; ri < nrows; ri++) {
				const TRow &row = g.rows[ri];
				want[ri] = row.pct_h >= 0.0f ? MAX(0.0f, grid_target * row.pct_h / 100.0f - row.height) : 0.0f;
				want_total += want[ri];
			}
			if (want_total > 0.0f) {
				const float granted = MIN(extra, want_total);
				for (int ri = 0; ri < nrows; ri++) {
					g.rows[ri].height += granted * want[ri] / want_total;
				}
				extra -= granted;
			}
			// The rest, to one class of rows: auto, else fixed, else the percentage ones.
			int cls = -1;
			float cls_sum = 0.0f;
			int cls_count = 0;
			for (int pass = 0; pass < 3 && cls < 0; pass++) {
				cls_sum = 0.0f;
				cls_count = 0;
				for (const TRow &row : g.rows) {
					const bool in = pass == 0 ? (row.pct_h < 0.0f && !row.fixed_h) : (pass == 1 ? (row.pct_h < 0.0f) : true);
					if (in) {
						cls_sum += row.height;
						cls_count++;
					}
				}
				if (cls_count > 0) {
					cls = pass;
				}
			}
			if (extra > 0.0f && cls >= 0) {
				for (TRow &row : g.rows) {
					const bool in = cls == 0 ? (row.pct_h < 0.0f && !row.fixed_h) : (cls == 1 ? (row.pct_h < 0.0f) : true);
					if (in) {
						row.height += cls_sum > 0.0f ? extra * row.height / cls_sum : extra / cls_count;
					}
				}
			}
			rows_h = 0.0f;
			for (TRow &row : g.rows) {
				row.height = snap_lu(row.height);
				rows_h += row.height;
			}
			grid_h = rows_h + (nrows + 1) * sp_v;
		}
	}

	// ---- Row positions.
	const float grid_top = cap_top_h + tb.border.top + tb.padding.top;
	float y = grid_top + sp_v;
	for (TRow &row : g.rows) {
		row.y = y;
		y += row.height + sp_v;
	}

	// ---- Place the cells, aligning their content vertically.
	for (const TCell &c : g.cells) {
		float h = (c.rowspan - 1) * sp_v;
		for (int r = c.row; r < c.row + c.rowspan; r++) {
			h += g.rows[r].height;
		}
		const TRow &row = g.rows[c.row];
		const VerticalAlign::Kind va = b(c.box).frag_top ? VerticalAlign::TOP : st(c.box).vertical_align.kind;
		bool relaid = false;
		if (h > c.natural_h + 0.01f && has_percent_height_below(*this, c.box)) {
			relaid = true;
			// Blink lays a cell the row stretched out again at the height the row gave it (one that is as tall as it measured keeps what
			// the first layout made of a percentage height, which was auto): a percentage height below resolves against that, not
			// against the content the first layout measured. What vertical-align places (c.content_h) stays the first layout's.
			float w = (c.colspan - 1) * sp_h;
			for (int k = c.col; k < c.col + c.colspan; k++) {
				w += g.cols[k].w;
			}
			Box &cb0 = b(c.box);
			cb0.border_rect = Rect2();
			cb0.forced_width = -1.0f;
			AvailableSpace sp2;
			sp2.width = w;
			sp2.forced_width = snap_lu(w);
			sp2.forced_height = snap_lu(h);
			eng.layout_box(c.box, sp2, inner_w, -1.0f);
		}
		const bool kept = c.kept && !relaid;
		float dy = 0.0f;
		if (va == VerticalAlign::MIDDLE) {
			dy = snap_lu(MAX(0.0f, h - c.content_h) / 2.0f);
		} else if (va == VerticalAlign::BOTTOM) {
			dy = MAX(0.0f, h - c.content_h);
		} else if (va != VerticalAlign::TOP && c.rowspan == 1 && row.has_baseline_cells) {
			const float bl = Math::is_nan(c.baseline) ? 0.0f : c.baseline - b(c.box).border_rect.position.y;
			dy = MAX(0.0f, row.baseline - bl);
		}
		Box &cb = b(c.box);
		// The content (the children and the lines) is where the last placement left it, `cb.rare().cell_dy` down, when the cell answered from the
		// cache; a cell laid out now has none of it (layout_block() clears it).
		const float content_shift = dy - cb.rare().cell_dy;
		if (content_shift != 0.0f) {
			for (BoxId k = cb.first_child; k != INVALID_BOX; k = b(k).next_sibling) {
				shift_subtree(k, Vector2(0.0f, content_shift), false);
			}
			Box &cb3 = b(c.box);
			for (int i = 0; i < cb3.lines.size(); i++) {
				cb3.lines.write[i].rect.position.y += content_shift;
				cb3.lines.write[i].baseline += content_shift;
			}
		}
		if (dy != 0.0f) {
			// (The baselines are what the layout or the cache gave, without the shift.)
			Box &cb3 = b(c.box);
			if (!Math::is_nan(cb3.first_baseline)) {
				cb3.first_baseline += dy;
			}
			if (!Math::is_nan(cb3.last_baseline)) {
				cb3.last_baseline += dy;
			}
		}
		Box &cb4 = b(c.box);
		const float final_h = MAX(h, c.natural_h);
		if (kept && eng.cache_enabled && (content_shift != 0.0f || final_h != cb4.rare().cell_h)) {
			// Kept geometry that the table changed: what moved inside the cell (or its size) is not what the painter has, nor what its overflow
			// was worked out from.
			tree.damage.mark_subtree(c.box);
			cb4.hit_ink_valid = false;
		}
		cb4.rare_mut().cell_dy = dy;
		cb4.rare_mut().cell_h = final_h;
		cb4.border_rect.size.y = final_h;
		eng.move_box(c.box, Vector2(g.cols[c.col].x, row.y) - cb4.border_rect.position);
	}

	// The grid lines a border-collapse table's borders are painted along (resolve_collapsed_borders() made the edges).
	if (tb.style->border_collapse) {
		auto cg_it = tree.collapsed_grids.find(p_table);
		if (cg_it && (int)cg_it->value.col_lines.size() == n + 1 && (int)cg_it->value.row_lines.size() == nrows + 1) {
			CollapsedGrid &cg = cg_it->value;
			for (int i = 0; i < n; i++) {
				cg.col_lines[i] = g.cols[i].x;
			}
			if (n > 0) {
				cg.col_lines[n] = g.cols[n - 1].x + g.cols[n - 1].w;
			}
			for (int i = 0; i < nrows; i++) {
				cg.row_lines[i] = g.rows[i].y;
			}
			if (nrows > 0) {
				cg.row_lines[nrows] = g.rows[nrows - 1].y + g.rows[nrows - 1].height;
			}
		}
	}

	// ---- Rows, row groups, columns.
	const float row_x = n > 0 ? g.cols[0].x : inner_l + sp_h;
	for (const TRow &row : g.rows) {
		b(row.box).border_rect = Rect2(row_x, row.y, grid_w, row.height);
		b(row.box).margin = EdgeSizes();
	}
	for (const TGroupInfo &gi : g.groups) {
		if (gi.box != INVALID_BOX && gi.last_row < gi.first_row) {
			b(gi.box).border_rect = Rect2(); // an empty group has no place of its own (a table laid out again must not keep the last one)
		}
		if (gi.box == INVALID_BOX || gi.last_row < gi.first_row) {
			continue;
		}
		const TRow &first = g.rows[gi.first_row];
		const TRow &last = g.rows[gi.last_row];
		b(gi.box).border_rect = Rect2(row_x, first.y, grid_w, last.y + last.height - first.y);
	}
	for (const TColBox &cbx : g.col_boxes) {
		const int last = MIN(cbx.col + cbx.span, n) - 1;
		if (cbx.col >= n) {
			if (cbx.box != INVALID_BOX) {
				b(cbx.box).border_rect = Rect2();
			} else if (cbx.group != INVALID_BOX) {
				b(cbx.group).border_rect = Rect2();
			}
			continue;
		}
		const float cx = g.cols[cbx.col].x;
		const Rect2 r(cx, grid_top + sp_v, g.cols[last].x + g.cols[last].w - cx, rows_h + MAX(0, nrows - 1) * sp_v);
		if (cbx.box != INVALID_BOX) {
			b(cbx.box).border_rect = r;
		} else if (cbx.group != INVALID_BOX) {
			b(cbx.group).border_rect = r;
		}
	}
	for (BoxId cg : g.colgroup_boxes) {
		bool any = false;
		Rect2 u;
		for (const TColBox &cbx : g.col_boxes) {
			if (cbx.group != cg || cbx.col >= n) {
				continue;
			}
			const int last = MIN(cbx.col + cbx.span, n) - 1;
			const Rect2 r(g.cols[cbx.col].x, grid_top + sp_v, g.cols[last].x + g.cols[last].w - g.cols[cbx.col].x, rows_h + MAX(0, nrows - 1) * sp_v);
			u = any ? u.merge(r) : r;
			any = true;
		}
		b(cg).border_rect = any ? u : Rect2();
	}

	// ---- Captions below the grid.
	float below_y = grid_top + grid_h + tb.padding.bottom + tb.border.bottom;
	for (int i = 0; i < (int)g.cap_bottom.size(); i++) {
		eng.move_box(g.cap_bottom[i], Vector2(0.0f, below_y));
		below_y += cap_bottom_heights[i];
	}

	// The table's baseline is its first row's, and Chrome 159 takes it from the bottom of the content box of that row's single-row cells (the
	// lowest one), not from their first line: an inline-table sits on the bottom of its first cell's content, however many lines it has and
	// wherever vertical-align puts them (probed over thirty tables: captions, rowspans, thead and tfoot, row heights, padding and borders).
	float table_baseline = NAN;
	for (const TCell &c : g.cells) {
		if (c.row == 0 && c.rowspan == 1) {
			const Box &cell = b(c.box);
			const float content_bottom = cell.border_rect.position.y + cell.border_rect.size.y - cell.border.bottom - cell.padding.bottom;
			table_baseline = Math::is_nan(table_baseline) ? content_bottom : MAX(table_baseline, content_bottom);
		}
	}
	b(p_table).first_baseline = table_baseline;
	b(p_table).last_baseline = table_baseline;
	return cap_top_h + grid_h + cap_bottom_h;
}

} // namespace HtmlUI
