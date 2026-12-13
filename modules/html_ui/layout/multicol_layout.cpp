/**************************************************************************/
/*  multicol_layout.cpp                                                   */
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

#include "../dom/html_limits.h"
#include "layout_internal.h"

// Multi-column layout (CSS Multicol 1) and the fragmentation it needs (CSS Break 3), matched to Chrome.
//
// A multicol container lays its content out as one tall column per run of children (a run ends at a `column-span: all` child,
// which is laid out across the whole width between two runs). That is plain block flow at the used column width, so floats,
// margin collapsing, inline layout and incremental caching are the engine's own. The tall flow is then cut into columns:
//
//   1. Every place the flow may be cut (between block siblings, between lines, inside the free space of a box with a height) is
//      listed with how good a place it is: a forced break (break-before/after: column), a perfect one, one that violates
//      break-inside/before/after: avoid, one that violates orphans or widows.
//   2. The columns are filled greedily: each takes everything up to the last good break that fits its height. Balancing starts
//      from the content height over the column count and grows by the least amount that changes any column's content, which is
//      what Chrome does (it re-runs layout where this re-runs the choice, which is cheap).
//   3. Everything is moved into the column it starts in. A block that spans a break is cut: it keeps one rectangle per column
//      (Box::block_fragments, box-decoration-break: slice), and its lines and children move one by one. Atomic things (replaced
//      boxes, scroll containers, floats, nested multicol containers, inline-blocks) stay whole.
//
// Flex and grid containers and tables are cut too. Their items sit side by side as well as one below the other, so the cuts are
// found by bands (MulticolState::collect_bands()): the items that overlap in the block direction (a grid row, a flex line, a table
// row) are a band, the flow may be cut between two bands, and through a band wherever every item it passes allows it (between
// the lines of all of them, or in the space an item is stretched into past its content). A table's row groups end with their last
// row; the spacing after the last row of the table that ends a set takes no room in the last column.
//
// A column-height (Multicol 2) cuts the columns into rows of that height, `column-wrap: wrap` puts rows under one another
// (arrange()); only the last row is balanced.
//
// Differences from Chrome that remain: nested multicol containers are not cut across the outer columns (they move whole to the
// next column when they do not fit), a `thead` and `tfoot` are not repeated in each column (Chrome 159 does not either), a
// forced break inside a band is ignored, and `column-span: all` only applies to children of the multicol container, not to deeper
// descendants (Chrome splits the boxes in between around it).

namespace HtmlUI {

namespace {

constexpr float MC_EPS = 0.02f;

// How good a place to cut is, as Blink ranks them: a perfect break, then one that violates a break-avoid, then one that
// leaves fewer lines than `widows` for the next column, then one that leaves fewer than `orphans` in this one. Balanced
// columns grow until they need neither an avoid nor an orphans violation (a widows violation is accepted).
enum McAppeal : uint8_t {
	MC_ORPHANS = 0,
	MC_WIDOWS = 1,
	MC_AVOID = 2,
	MC_PERFECT = 3,
};

struct McCandidate {
	float y = 0.0f; // natural y of the top of what starts the next column
	float start = 0.0f; // where the next column starts: y, or y less the margin a forced break keeps
	float prev_end = 0.0f; // natural bottom of the content that stays in this column
	uint8_t kind = MC_PERFECT; // MC_PERFECT, or MC_AVOID inside a break-inside: avoid box or beside a break-before/after: avoid
	// A cut between two lines of a paragraph: its lines and how many precede the cut, for orphans and widows.
	const Vector<LineBox> *lines = nullptr;
	int line_idx = 0;
	int orphans = 2;
	int widows = 2;
	bool forced = false;
	bool continuous = false; // free space from prev_end to y: the column may end anywhere in it
	// box-decoration-break: clone on the blocks this cut passes through: the block-end edges the column spends under the content that
	// stays (they are repeated there) and the block-start edges it spends above the content that follows, in the next column.
	float res_bottom = 0.0f;
	float res_top = 0.0f;
};

struct McFill {
	LocalVector<float> starts; // natural y where each column starts
	LocalVector<float> ends; // natural bottom of the content of each column but the last
	LocalVector<float> tops; // per column: the repeated block-start edges it holds above its content (0 for the first)
	LocalVector<float> bots; // per column but the last: the repeated block-end edges it holds under its content
	float shortage = INFINITY; // the least extra height that changes what some column holds
	bool overflowed = false; // a column holds something taller than itself
	bool imperfect = false; // a column ends at a break that violates an avoid, orphans or widows
};

void mc_fill(const LocalVector<McCandidate> &p_cands, float p_y0, float p_end, float p_height, McFill &r_out, float p_top0 = 0.0f) {
	r_out.starts.clear();
	r_out.ends.clear();
	r_out.tops.clear();
	r_out.bots.clear();
	r_out.tops.push_back(p_top0);
	float cur_top = p_top0;
	r_out.shortage = INFINITY;
	r_out.overflowed = false;
	r_out.imperfect = false;
	r_out.starts.push_back(p_y0);
	float s = p_y0;
	uint32_t ci = 0;
	for (int guard = 0; guard < 200000; guard++) {
		const float limit = p_height == INFINITY ? INFINITY : s + p_height - cur_top;
		while (ci < p_cands.size() && p_cands[ci].y <= s + MC_EPS) {
			ci++;
		}
		int pick = -1;
		int best = -1;
		int best_kind = -1;
		int best_remaining = 0;
		bool forced = false;
		float cont_at = NAN; // a break inside a free region
		const Vector<LineBox> *cached_lines = nullptr;
		int cached_first = 0;
		float nonfit = INFINITY;
		for (uint32_t i = ci; i < p_cands.size(); i++) {
			const McCandidate &k = p_cands[i];
			if (k.prev_end + k.res_bottom > limit + MC_EPS) {
				nonfit = k.prev_end + k.res_bottom - limit;
				break;
			}
			int kind = k.kind;
			if (k.lines) {
				if (cached_lines != k.lines) {
					cached_lines = k.lines;
					cached_first = 0;
					while (cached_first < k.lines->size() && (*k.lines)[cached_first].rect.position.y < s - MC_EPS) {
						cached_first++;
					}
				}
				const int in_column = k.line_idx - cached_first;
				if (in_column < k.orphans) {
					kind = MIN(kind, (int)MC_ORPHANS);
				} else if (k.lines->size() - k.line_idx < k.widows) {
					kind = MIN(kind, (int)MC_WIDOWS);
				}
			}
			if (k.forced) {
				pick = (int)i;
				forced = true;
				break;
			}
			if (k.continuous) {
				if (limit - k.res_bottom < k.y - MC_EPS && limit - k.res_bottom > s + MC_EPS) {
					if (kind >= best_kind) {
						best = (int)i;
						best_kind = kind;
						cont_at = limit - k.res_bottom;
					}
				}
				continue;
			}
			// Among cuts that all leave too few lines for the next column, the one that leaves the most.
			const int remaining = k.lines ? (int)k.lines->size() - k.line_idx : 0;
			if (kind > best_kind || (kind == best_kind && (kind != MC_WIDOWS || remaining >= best_remaining))) {
				best = (int)i;
				best_kind = kind;
				best_remaining = remaining;
				cont_at = NAN;
			}
		}
		float next_start;
		float prev_end;
		int chosen = -1;
		if (forced) {
			chosen = pick;
			next_start = p_cands[pick].start;
			prev_end = p_cands[pick].prev_end;
			ci = (uint32_t)pick + 1; // this cut is used up: the margin a forced break keeps puts the next column before it
		} else if (p_end <= limit + MC_EPS) {
			break; // the rest fits
		} else if (best >= 0) {
			if (best_kind == MC_ORPHANS || best_kind == MC_AVOID) {
				r_out.imperfect = true;
			}
			chosen = best;
			if (!Math::is_nan(cont_at)) {
				next_start = cont_at;
				prev_end = cont_at;
			} else {
				next_start = p_cands[best].start;
				prev_end = p_cands[best].prev_end;
				ci = (uint32_t)best + 1;
			}
		} else if (ci < p_cands.size()) {
			// Nothing fits: the column overflows up to the first place it may end.
			r_out.overflowed = true;
			const McCandidate &k = p_cands[ci];
			chosen = (int)ci;
			next_start = k.continuous ? k.y : k.start;
			prev_end = k.continuous ? k.y : k.prev_end;
			ci++;
			r_out.shortage = MIN(r_out.shortage, MAX(MC_EPS, k.prev_end - limit));
		} else {
			r_out.overflowed = true; // nothing to cut at: the last column holds it all
			r_out.shortage = MIN(r_out.shortage, MAX(MC_EPS, p_end - limit));
			break;
		}
		if (!forced) {
			float sh = nonfit;
			if (p_end > limit) {
				sh = MIN(sh, p_end - limit);
			}
			if (sh > MC_EPS) {
				r_out.shortage = MIN(r_out.shortage, sh);
			}
		}
		if (next_start <= s + MC_EPS) {
			next_start = s + MC_EPS * 2.0f;
		}
		r_out.ends.push_back(prev_end);
		r_out.starts.push_back(next_start);
		r_out.bots.push_back(chosen >= 0 ? p_cands[chosen].res_bottom : 0.0f);
		cur_top = chosen >= 0 ? p_cands[chosen].res_top : 0.0f;
		r_out.tops.push_back(cur_top);
		s = next_start;
		if (UpdateBudget::exceeded()) {
			break;
		}
	}
}

// The column height that balances the content of p_y0..p_end over p_count columns, within p_limit.
float mc_balance(const LocalVector<McCandidate> &p_cands, float p_y0, float p_end, float p_trailing_margin, int p_count, float p_limit, McFill &r_out, float p_top0 = 0.0f) {
	// Chrome's first guess counts the margin after the last block too (it takes no room in a column).
	float h = ceil_lu(MAX(0.0f, p_end + p_trailing_margin - p_y0 + p_top0) / (float)p_count);
	if (h > p_limit) {
		h = p_limit;
	}
	for (int iter = 0; iter < 400; iter++) {
		mc_fill(p_cands, p_y0, p_end, h, r_out, p_top0);
		if ((int)r_out.starts.size() <= p_count && !r_out.overflowed && !r_out.imperfect) {
			break;
		}
		if (h >= p_limit - MC_EPS || r_out.shortage == INFINITY || UpdateBudget::exceeded()) {
			break;
		}
		h = MIN(p_limit, h + MAX(r_out.shortage, 1.0f / 64.0f));
	}
	return h;
}

// Where the flow of a band of side by side items (a grid or flex line, a table row) may be cut: a cut has to be allowed by every
// item that it passes through, so each item's own cuts become a list of allowed intervals and the lists are intersected.
struct McIv {
	float lo = 0.0f;
	float hi = 0.0f;
	float pe = -INFINITY; // the lowest bottom of what stays above a cut in the interval
	uint8_t kind = MC_PERFECT;
	int ncons = 0; // how many items' own cuts this one is made of
	int src = -1; // the candidate it came from when ncons is 1
};

void mc_iv_normalize(LocalVector<McIv> &r_list) {
	if (r_list.size() < 2) {
		return;
	}
	struct Cmp {
		bool operator()(const McIv &p_a, const McIv &p_b) const { return p_a.lo < p_b.lo || (p_a.lo == p_b.lo && p_a.hi < p_b.hi); }
	};
	r_list.sort_custom<Cmp>();
	uint32_t w = 0;
	for (uint32_t i = 1; i < r_list.size(); i++) {
		McIv &a = r_list[w];
		const McIv &c = r_list[i];
		if (c.lo <= a.hi + MC_EPS) {
			a.hi = MAX(a.hi, c.hi);
			a.pe = MAX(a.pe, c.pe);
			a.kind = MIN(a.kind, c.kind);
			a.ncons += c.ncons;
			if (a.src < 0) {
				a.src = c.src;
			}
		} else {
			r_list[++w] = c;
		}
	}
	r_list.resize(w + 1);
}

void mc_iv_intersect(const LocalVector<McIv> &p_a, const LocalVector<McIv> &p_b, LocalVector<McIv> &r_out) {
	r_out.clear();
	uint32_t i = 0, j = 0;
	while (i < p_a.size() && j < p_b.size()) {
		const McIv &a = p_a[i];
		const McIv &b = p_b[j];
		const float lo = MAX(a.lo, b.lo);
		const float hi = MIN(a.hi, b.hi);
		if (lo <= hi + MC_EPS) {
			McIv r;
			r.lo = lo;
			r.hi = MAX(lo, hi);
			r.pe = MAX(a.pe, b.pe);
			r.kind = MIN(a.kind, b.kind);
			r.ncons = a.ncons + b.ncons;
			r.src = a.src >= 0 ? a.src : b.src;
			r_out.push_back(r);
		}
		if (a.hi < b.hi) {
			i++;
		} else {
			j++;
		}
	}
}

} // namespace

// The column geometry and the sets of one multicol container while it is being laid out.
struct MulticolState {
	FlowCtx &ctx;
	BoxId box;
	float content_left = 0.0f;
	float width = 0.0f; // the whole content width
	float col_width = 0.0f;
	float gap = 0.0f;
	float pitch = 0.0f; // exact distance between the left edges of two columns
	int count = 1;
	bool rtl = false;
	float orphans_default = 2.0f;

	// The current set of columns: where each starts (natural y), the y it goes to, and the height they were given.
	const LocalVector<float> *starts = nullptr;
	const LocalVector<float> *tops = nullptr; // the repeated block-start edges (box-decoration-break: clone) at the top of each column
	float set_top = 0.0f;
	float set_height = 0.0f;
	// Rows of columns (column-height and column-wrap, CSS Multicol 2): with wrap_n > 0 column k sits in row k / wrap_n, at
	// position k % wrap_n, and a row is row_pitch under the one before. Columns from last_row_first are the last row's.
	int wrap_n = 0;
	float row_pitch = 0.0f;
	float col_h_full = 0.0f;
	int last_row_first = 0;
	float last_row_h = 0.0f;
	float trail_slack = 0.0f; // the border-spacing after the last row of a table that ends the set: it takes no room in the last column
	// What place() does is written here (McUndo) while a container's content is placed, so the next layout can take it back.
	LocalVector<McUndo> *journal = nullptr;

	void note_shift(BoxId p_id, const Vector2 &p_delta) {
		if (journal && p_delta != Vector2()) {
			McUndo u;
			u.kind = McUndo::SHIFT;
			u.box = p_id;
			u.d = p_delta;
			journal->push_back(u);
		}
	}

	MulticolState(FlowCtx &p_ctx, BoxId p_box) :
			ctx(p_ctx), box(p_box) {}

	float offset(int p_k) const { return snap_lu((float)p_k * pitch); }
	float dx(int p_k) const { return rtl ? (width - col_width) - offset(p_k) : offset(p_k); }

	int col_of(float p_y) const {
		const LocalVector<float> &st = *starts;
		int lo = 0, hi = (int)st.size() - 1;
		while (lo < hi) {
			const int mid = (lo + hi + 1) / 2;
			if (st[mid] <= p_y + MC_EPS) {
				lo = mid;
			} else {
				hi = mid - 1;
			}
		}
		return lo;
	}
	// Where the content of column p_k goes: everything in it sits under the block-start edges that cloned blocks repeat there.
	Vector2 delta(int p_k) const {
		const float top = tops && (uint32_t)p_k < tops->size() ? (*tops)[p_k] : 0.0f;
		if (wrap_n > 0) {
			return Vector2(dx(p_k % wrap_n), set_top + (float)(p_k / wrap_n) * row_pitch - (*starts)[p_k] + top);
		}
		return Vector2(dx(p_k), set_top - (*starts)[p_k] + top);
	}
	// The edges the cloned ancestors of p_box (up to the multicol container) repeat at the top of column p_k (p_top) and at the bottom
	// of column p_k (p_bottom, when they carry on into the next column).
	void clone_ancestor_edges(BoxId p_box, int p_k, float &r_top, float &r_bottom) const {
		r_top = 0.0f;
		r_bottom = 0.0f;
		const float col_start = (*starts)[p_k];
		const float next_start = (uint32_t)(p_k + 1) < starts->size() ? (*starts)[p_k + 1] : INFINITY;
		for (BoxId a = ctx.b(p_box).parent; a != INVALID_BOX && a != box; a = ctx.b(a).parent) {
			const Box &ab = ctx.b(a);
			if (!ab.style || ab.style->box_decoration_break != 1) {
				continue;
			}
			const float a_top = ab.border_rect.position.y;
			const float a_bottom = a_top + ab.border_rect.size.y;
			if (a_top < col_start - MC_EPS && a_bottom > col_start + MC_EPS) {
				r_top += ab.border.top + ab.padding.top;
			}
			if (a_bottom > next_start + MC_EPS && a_top < next_start - MC_EPS) {
				r_bottom += ab.border.bottom + ab.padding.bottom;
			}
		}
	}
	// Where column p_k ends, for the pieces of a box that is cut at its end.
	float column_bottom(int p_k) const {
		if (wrap_n > 0) {
			return set_top + (float)(p_k / wrap_n) * row_pitch + (p_k >= last_row_first ? last_row_h : col_h_full);
		}
		return set_top + set_height;
	}

	// Decides the columns of one set of content (p_cands, from p_y0 to p_end) and how tall the set is: fills the columns, balances
	// them, and with a column-height cuts them into rows. Fills r_fill, points `starts` at it, and returns the set's height.
	float arrange(const ComputedStyle &p_style, const LocalVector<McCandidate> &p_cands, float p_y0, float p_end, float p_trailing, float p_avail, bool p_final, McFill &r_fill) {
		const bool balance = p_style.column_fill == 0;
		wrap_n = 0;
		row_pitch = 0.0f;
		last_row_first = 0;
		float height = -1.0f;
		if (p_style.column_height.kind == Length::FIXED) {
			height = MAX(0.0f, p_style.column_height.px);
			if (p_avail != INFINITY) {
				height = MIN(height, p_avail);
			}
		}
		const bool wrap = p_style.column_wrap == 2 || (p_style.column_wrap == 0 && height >= 0.0f);
		if (height < 0.0f && p_style.column_wrap == 2 && p_avail != INFINITY) {
			height = p_avail;
		}
		starts = &r_fill.starts;
		tops = &r_fill.tops;
		set_top = p_y0;
		if (height < 0.0f) {
			float hcol;
			if (balance) {
				hcol = mc_balance(p_cands, p_y0, p_end, p_trailing, count, p_avail, r_fill);
			} else {
				hcol = p_avail;
				mc_fill(p_cands, p_y0, p_end, hcol, r_fill);
			}
			if (hcol == INFINITY) {
				hcol = 0.0f;
				for (uint32_t k = 0; k < r_fill.starts.size(); k++) {
					const float e = k < r_fill.ends.size() ? r_fill.ends[k] : p_end;
					hcol = MAX(hcol, e - r_fill.starts[k]);
				}
			}
			set_height = hcol;
			col_h_full = last_row_h = hcol;
			return hcol;
		}
		mc_fill(p_cands, p_y0, p_end, height, r_fill);
		const int m = (int)r_fill.starts.size();
		const int full_rows = wrap ? (m - 1) / MAX(1, count) : 0;
		float last_h = height;
		if (balance && (wrap || m <= count)) {
			// Only the last row's columns are balanced.
			const int t = wrap ? full_rows * count : 0;
			McFill tail;
			last_h = mc_balance(p_cands, r_fill.starts[t], p_end, p_trailing, count, height, tail, r_fill.tops[t]);
			r_fill.starts.resize(t);
			r_fill.tops.resize(t);
			if (r_fill.ends.size() > (uint32_t)t) {
				r_fill.ends.resize(t);
			}
			if (r_fill.bots.size() > (uint32_t)t) {
				r_fill.bots.resize(t);
			}
			for (uint32_t i = 0; i < tail.starts.size(); i++) {
				r_fill.starts.push_back(tail.starts[i]);
				r_fill.tops.push_back(tail.tops[i]);
			}
			for (uint32_t i = 0; i < tail.bots.size(); i++) {
				r_fill.bots.push_back(tail.bots[i]);
			}
			for (uint32_t i = 0; i < tail.ends.size(); i++) {
				r_fill.ends.push_back(tail.ends[i]);
			}
		}
		const float row_gap = s_row_gap;
		col_h_full = height;
		last_row_h = last_h;
		set_height = last_h;
		if (!wrap) {
			return p_final ? MAX(height, last_h) : last_h;
		}
		wrap_n = count;
		row_pitch = height + row_gap;
		last_row_first = full_rows * count;
		return (float)full_rows * row_pitch + (p_final ? height : last_h);
	}
	float s_row_gap = 0.0f;
	template <class T>
	void save_rows(T &r_set) const {
		r_set.wrap_n = wrap_n;
		r_set.row_pitch = row_pitch;
		r_set.col_h_full = col_h_full;
		r_set.last_row_first = last_row_first;
		r_set.last_row_h = last_row_h;
	}

	// ---- Where the flow may be cut ----

	static bool is_avoid(uint8_t p_v) { return p_v == BREAK_AVOID || p_v == BREAK_AVOID_COLUMN; }
	static bool is_forced(uint8_t p_v) { return p_v == BREAK_COLUMN; }

	bool monolithic(BoxId p_id) {
		const Box &bx = ctx.b(p_id);
		if ((bx.type != BOX_BLOCK_CONTAINER && bx.type != BOX_FLEX && bx.type != BOX_GRID) || bx.inline_level || !bx.style) {
			return true;
		}
		const ComputedStyle &s = *bx.style;
		if (s.float_side != 0 || s.is_scroll_container() || s.is_multicol() || (ctx.eng.size_axes(p_id) & CONTAINER_AXIS_BLOCK)) {
			return true;
		}
		return false;
	}

	// A container whose children sit side by side as well as one below the other (flex and grid containers, table row groups and
	// rows, and the table itself, whose caption may come after its rows): its cuts are found by bands, not by sibling order.
	bool multi_item(BoxId p_id) {
		const Box &bx = ctx.b(p_id);
		if (bx.type == BOX_FLEX || bx.type == BOX_GRID) {
			return true;
		}
		if (bx.type != BOX_BLOCK_CONTAINER || !bx.style) {
			return false;
		}
		const Display d = bx.style->display;
		return d == DISPLAY_TABLE || d == DISPLAY_TABLE_ROW_GROUP || d == DISPLAY_TABLE_HEADER_GROUP || d == DISPLAY_TABLE_FOOTER_GROUP || d == DISPLAY_TABLE_ROW;
	}

	bool in_flow_block(BoxId p_id) {
		const Box &bx = ctx.b(p_id);
		if (bx.style && (bx.style->display == DISPLAY_TABLE_COLUMN || bx.style->display == DISPLAY_TABLE_COLUMN_GROUP)) {
			return false; // no box of their own
		}
		return !ctx.is_out_of_flow(p_id) && !ctx.is_float(p_id) && !ctx.is_outside_marker(p_id);
	}

	BoxId first_in_flow(BoxId p_id) {
		for (BoxId c = ctx.b(p_id).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
			if (in_flow_block(c)) {
				return c;
			}
		}
		return INVALID_BOX;
	}
	BoxId last_in_flow(BoxId p_id) {
		BoxId r = INVALID_BOX;
		for (BoxId c = ctx.b(p_id).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
			if (in_flow_block(c)) {
				r = c;
			}
		}
		return r;
	}

	// The vertical border-spacing after the last row of a separated-borders table that ends the flow of p_id (through its last
	// children), which Chrome does not ask a column to have room for.
	float trailing_spacing(BoxId p_id) {
		for (int depth = 0; depth < 64 && p_id != INVALID_BOX; depth++) {
			const Box &bx = ctx.b(p_id);
			if (!bx.style || monolithic(p_id) || bx.has_inline_children) {
				return 0.0f;
			}
			if (bx.style->display == DISPLAY_TABLE) {
				return bx.style->border_collapse ? 0.0f : (bx.border.bottom + bx.padding.bottom > 0.0f ? 0.0f : bx.style->border_spacing_v);
			}
			if (bx.border.bottom + bx.padding.bottom > 0.0f || bx.type != BOX_BLOCK_CONTAINER) {
				return 0.0f;
			}
			p_id = last_in_flow(p_id);
		}
		return 0.0f;
	}

	// 0 auto, 1 avoid, 2 forced: the break-before or break-after of a box, with that of its first or last descendant block
	// (a forced break there is a break before or after the box).
	int effective_break(BoxId p_id, bool p_before) {
		int r = 0;
		for (int depth = 0; depth < 64 && p_id != INVALID_BOX; depth++) {
			const Box &bx = ctx.b(p_id);
			if (!bx.style) {
				break;
			}
			const uint8_t v = p_before ? bx.style->break_before : bx.style->break_after;
			r = MAX(r, is_forced(v) ? 2 : (is_avoid(v) ? 1 : 0));
			if (monolithic(p_id) || multi_item(p_id) || bx.has_inline_children) {
				break;
			}
			p_id = p_before ? first_in_flow(p_id) : last_in_flow(p_id);
		}
		return r;
	}

	// The cuts between the in-flow blocks p_first..p_last (p_last INVALID_BOX: to the last sibling) and inside each of them.
	void collect_sequence(BoxId p_first, BoxId p_last, bool p_avoid, LocalVector<McCandidate> &r_out) {
		BoxId prev = INVALID_BOX;
		for (BoxId c = p_first; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
			if (in_flow_block(c)) {
				if (prev != INVALID_BOX) {
					McCandidate k;
					const Box &pb = ctx.b(prev);
					const Box &cb = ctx.b(c);
					k.y = cb.border_rect.position.y;
					k.start = k.y;
					k.prev_end = pb.border_rect.position.y + pb.border_rect.size.y;
					k.kind = p_avoid ? MC_AVOID : MC_PERFECT;
					const int after = effective_break(prev, false);
					const int before = effective_break(c, true);
					if (after == 2 || before == 2) {
						k.forced = true;
						k.start = k.y - MAX(0.0f, cb.margin.top);
					} else if (after == 1 || before == 1) {
						k.kind = MC_AVOID;
					}
					r_out.push_back(k);
				}
				collect(c, p_avoid, r_out);
				prev = c;
			}
			if (c == p_last) {
				break;
			}
		}
	}

	// A table row a column cut passes through is laid out with its cells aligned to the top, whatever their vertical-align says (Chrome 159:
	// fragmentation takes the alignment away). Marks the cells of the rows between p_first and p_last (and unmarks the others); true when a mark
	// changed, which asks for the run to be laid out again.
	bool mark_cut_rows(BoxId p_first, BoxId p_last, const LocalVector<float> &p_starts) {
		bool changed = false;
		LocalVector<BoxId> stack;
		for (BoxId k = p_first;; k = ctx.b(k).next_sibling) {
			stack.push_back(k);
			if (k == p_last) {
				break;
			}
		}
		while (!stack.is_empty()) {
			const BoxId id = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			const Box &bx = ctx.b(id);
			if (bx.style && bx.style->display == DISPLAY_TABLE_ROW) {
				float top, bottom;
				item_extent(id, top, bottom);
				bool cut = false;
				for (uint32_t i = 1; i < p_starts.size() && !cut; i++) {
					cut = top < p_starts[i] - MC_EPS && bottom > p_starts[i] + MC_EPS;
				}
				for (BoxId c = bx.first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
					Box &cell = ctx.b(c);
					if (cell.frag_top != cut) {
						cell.frag_top = cut;
						changed = true;
						// The cell, its row, the table and what holds it up to the run were laid out with the old alignment: their caches
						// do not know the mark, so they must not answer the next layout.
						const BoxId top = ctx.b(p_last).parent;
						for (BoxId u = c; u != INVALID_BOX && u != top; u = ctx.b(u).parent) {
							ctx.cache_invalidate(u);
						}
					}
				}
			}
			for (BoxId c = bx.first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
				if (ctx.b(c).type != BOX_TEXT) {
					stack.push_back(c);
				}
			}
		}
		return changed;
	}

	// The extent an item takes in its band: its border box, and for a table row the cells it holds (a cell may span further rows).
	void item_extent(BoxId p_id, float &r_top, float &r_bottom) {
		const Box &bx = ctx.b(p_id);
		r_top = bx.border_rect.position.y;
		r_bottom = r_top + bx.border_rect.size.y;
		if (bx.style && bx.style->display == DISPLAY_TABLE_ROW) {
			for (BoxId c = bx.first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
				if (in_flow_block(c)) {
					r_bottom = MAX(r_bottom, ctx.b(c).border_rect.position.y + ctx.b(c).border_rect.size.y);
				}
			}
		}
	}

	// The cuts between and inside the items of a flex or grid container, a table or one of its row groups or rows. Items that
	// overlap in the block direction form a band (a row of a grid, a line of a flex container, a table row); between two bands the
	// flow may be cut, and through a band only where every item the cut passes allows it. `r_lo` is the bottom of the lowest item.
	bool collect_bands(BoxId p_id, bool p_avoid, LocalVector<McCandidate> &r_out, float &r_lo) {
		struct Item {
			BoxId id;
			float top;
			float bottom;
		};
		LocalVector<Item> items;
		for (BoxId c = ctx.b(p_id).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
			if (in_flow_block(c)) {
				Item it;
				it.id = c;
				item_extent(c, it.top, it.bottom);
				items.push_back(it);
			}
		}
		if (items.is_empty()) {
			return false;
		}
		struct ItemCmp {
			bool operator()(const Item &p_a, const Item &p_b) const { return p_a.top < p_b.top || (p_a.top == p_b.top && p_a.bottom < p_b.bottom); }
		};
		items.sort_custom<ItemCmp>();
		r_lo = -INFINITY;
		for (uint32_t i = 0; i < items.size(); i++) {
			r_lo = MAX(r_lo, items[i].bottom);
		}
		uint32_t first = 0;
		float prev_band_bottom = NAN;
		uint32_t prev_first = 0, prev_last = 0;
		while (first < items.size()) {
			// The band: the items from `first` while each starts above the bottom of the ones before it.
			float bt = items[first].top;
			float bb = items[first].bottom;
			uint32_t last = first + 1;
			while (last < items.size() && items[last].top < bb - MC_EPS) {
				bb = MAX(bb, items[last].bottom);
				last++;
			}
			// The cut between the previous band and this one.
			if (!Math::is_nan(prev_band_bottom)) {
				McCandidate k;
				k.y = bt;
				k.start = bt;
				k.prev_end = prev_band_bottom;
				k.kind = p_avoid ? MC_AVOID : MC_PERFECT;
				int after = 0, before = 0;
				float margin = 0.0f;
				for (uint32_t i = prev_first; i < prev_last; i++) {
					if (items[i].bottom >= prev_band_bottom - MC_EPS) {
						after = MAX(after, effective_break(items[i].id, false));
					}
				}
				for (uint32_t i = first; i < last; i++) {
					if (items[i].top <= bt + MC_EPS) {
						before = MAX(before, effective_break(items[i].id, true));
						margin = MAX(margin, ctx.b(items[i].id).margin.top);
					}
				}
				if (after == 2 || before == 2) {
					k.forced = true;
					k.start = k.y - MAX(0.0f, margin);
				} else if (after == 1 || before == 1) {
					k.kind = MC_AVOID;
				}
				r_out.push_back(k);
			}
			// Inside the band.
			if (last - first == 1 && bb > bt) {
				collect(items[first].id, p_avoid, r_out);
			} else {
				LocalVector<McCandidate> all;
				LocalVector<McIv> acc;
				McIv whole;
				whole.lo = -INFINITY;
				whole.hi = INFINITY;
				acc.push_back(whole);
				for (uint32_t i = first; i < last; i++) {
					LocalVector<McCandidate> own;
					collect(items[i].id, p_avoid, own);
					LocalVector<McIv> allowed;
					McIv r1;
					r1.lo = -INFINITY;
					r1.hi = items[i].top;
					allowed.push_back(r1);
					for (uint32_t c = 0; c < own.size(); c++) {
						McIv v;
						v.kind = own[c].kind;
						v.ncons = 1;
						if (own[c].continuous) {
							v.lo = own[c].prev_end;
							v.hi = own[c].y;
							v.pe = own[c].prev_end;
						} else {
							v.lo = v.hi = own[c].y;
							v.pe = own[c].prev_end;
							v.src = (int)all.size();
							all.push_back(own[c]);
						}
						allowed.push_back(v);
					}
					McIv r2;
					r2.lo = items[i].bottom;
					r2.hi = INFINITY;
					r2.pe = items[i].bottom;
					allowed.push_back(r2);
					mc_iv_normalize(allowed);
					LocalVector<McIv> next;
					mc_iv_intersect(acc, allowed, next);
					acc = next;
				}
				for (uint32_t i = 0; i < acc.size(); i++) {
					const McIv &v = acc[i];
					if (v.hi <= bt + MC_EPS || v.lo >= bb - MC_EPS) {
						continue;
					}
					McCandidate k;
					k.kind = v.kind;
					if (v.hi - v.lo > MC_EPS) {
						k.continuous = true;
						k.prev_end = MAX(v.lo, bt);
						k.y = MIN(v.hi, bb);
						k.start = k.y;
					} else {
						k.y = v.lo;
						k.start = v.lo;
						k.prev_end = v.pe > -INFINITY ? MIN(v.pe, v.lo) : v.lo;
						if (v.ncons == 1 && v.src >= 0) {
							k.lines = all[v.src].lines;
							k.line_idx = all[v.src].line_idx;
							k.orphans = all[v.src].orphans;
							k.widows = all[v.src].widows;
						}
					}
					r_out.push_back(k);
				}
			}
			prev_band_bottom = bb;
			prev_first = first;
			prev_last = last;
			first = last;
		}
		return true;
	}

	// The cuts inside the block p_id. p_root: the multicol container itself, which is not atomic to its own content.
	void collect(BoxId p_id, bool p_avoid, LocalVector<McCandidate> &r_out, bool p_root = false) {
		if (UpdateBudget::exceeded() || (!p_root && monolithic(p_id))) {
			return;
		}
		Box &bx = ctx.b(p_id);
		const ComputedStyle &s = *bx.style;
		const bool avoid = p_avoid || (!p_root && is_avoid(s.break_inside));
		const uint32_t first_cand = r_out.size();
		float lo = 0.0f;
		bool have_lo = false;
		if (bx.has_inline_children) {
			const int n = (int)bx.lines.size();
			for (int i = 1; i < n; i++) {
				McCandidate c;
				c.y = bx.lines[i].rect.position.y;
				c.start = c.y;
				c.prev_end = bx.lines[i - 1].rect.position.y + bx.lines[i - 1].rect.size.y;
				c.kind = avoid ? MC_AVOID : MC_PERFECT;
				c.lines = &bx.lines;
				c.line_idx = i;
				c.orphans = s.orphans;
				c.widows = s.widows;
				r_out.push_back(c);
			}
			if (n > 0) {
				lo = bx.lines[n - 1].rect.position.y + bx.lines[n - 1].rect.size.y;
				have_lo = true;
			}
		} else {
			collect_sequence(bx.first_child, INVALID_BOX, avoid, r_out);
			const BoxId last = last_in_flow(p_id);
			if (last != INVALID_BOX) {
				lo = ctx.b(last).border_rect.position.y + ctx.b(last).border_rect.size.y;
				have_lo = true;
			}
		}
		// Free space inside the box (a height or min-height it does not fill, or no content at all) may be cut anywhere.
		bool sized = !p_root && (s.height.kind == Length::FIXED || (s.min_height.kind == Length::FIXED && s.min_height.px > 0.0f));
		if (!p_root && !sized && have_lo && bx.parent != INVALID_BOX) {
			// An item of a flex or grid container or a table cell is stretched to its line, row or track: space past its content.
			const Box &pb = ctx.b(bx.parent);
			if (pb.type == BOX_FLEX || pb.type == BOX_GRID || (pb.style && pb.style->display == DISPLAY_TABLE_ROW)) {
				const float hi_edge = bx.border_rect.position.y + bx.border_rect.size.y - bx.border.bottom - bx.padding.bottom;
				const BoxId lc = bx.has_inline_children ? INVALID_BOX : last_in_flow(p_id);
				const float trailing = lc != INVALID_BOX ? MAX(0.0f, ctx.b(lc).margin.bottom) : 0.0f;
				sized = hi_edge - lo - trailing > MC_EPS;
			}
		}
		if (!p_root && (!have_lo || sized)) {
			const float top = bx.border_rect.position.y;
			const float bottom = top + bx.border_rect.size.y;
			if (!have_lo) {
				lo = top + bx.border.top + bx.padding.top;
			}
			const float hi = bottom - bx.border.bottom - bx.padding.bottom;
			if (hi - lo > MC_EPS) {
				McCandidate k;
				k.continuous = true;
				k.prev_end = lo;
				k.y = hi;
				k.start = hi;
				k.kind = avoid ? MC_AVOID : MC_PERFECT;
				r_out.push_back(k);
			}
		}
		if (!p_root && s.box_decoration_break == 1) {
			// A cut inside a block that clones its edges repeats them: the block-end edges under the content that stays in the column
			// and the block-start edges above what goes on in the next.
			const float top_edge = bx.border.top + bx.padding.top;
			const float bottom_edge = bx.border.bottom + bx.padding.bottom;
			for (uint32_t i = first_cand; i < r_out.size(); i++) {
				r_out[i].res_top += top_edge;
				r_out[i].res_bottom += bottom_edge;
			}
		}
	}

	// ---- Moving things into their columns ----

	void shift_line_box(Box &p_ifc, int p_line, const Vector2 &p_delta) {
		LineBox &l = p_ifc.lines.write[p_line];
		l.rect.position += p_delta;
		l.baseline += p_delta.y;
	}

	int line_at(const Box &p_ifc, float p_y) const {
		int found = 0;
		for (int i = 0; i < (int)p_ifc.lines.size(); i++) {
			if (p_ifc.lines[i].rect.position.y <= p_y + MC_EPS) {
				found = i;
			} else {
				break;
			}
		}
		return found;
	}

	// The content of an inline formatting context: each text fragment, inline fragment and atomic inline goes with its line.
	// `p_lines` holds each line's delta, from where the lines were before they moved.
	void move_inline_content(BoxId p_ifc, const LocalVector<float> &p_line_top, const LocalVector<Vector2> &p_deltas, BoxId p_parent, bool p_note = false) {
		auto delta_for = [&](float p_y) {
			int found = 0;
			for (uint32_t i = 0; i < p_line_top.size(); i++) {
				if (p_line_top[i] <= p_y + MC_EPS) {
					found = (int)i;
				} else {
					break;
				}
			}
			return p_deltas[found];
		};
		if (p_parent == p_ifc && ctx.b(p_ifc).first_line_style) {
			// The first line's background rectangle goes with the line.
			McUndo u;
			u.kind = McUndo::FIRST_LINE;
			u.box = p_ifc;
			for (int i = 0; i < ctx.b(p_ifc).inline_fragments.size(); i++) {
				InlineFragment &f = ctx.b(p_ifc).inline_fragments.write[i];
				const Vector2 d = delta_for(f.border_rect.position.y + f.border_rect.size.y * 0.5f);
				f.border_rect.position += d;
				u.v.push_back(d);
			}
			if (p_note && journal && !u.v.is_empty()) {
				journal->push_back(u);
			}
		}
		for (BoxId c = ctx.b(p_parent).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
			Box &cb = ctx.b(c);
			if (cb.type == BOX_TEXT) {
				Rect2 u;
				bool have = false;
				McUndo un;
				un.kind = McUndo::TEXT;
				un.box = c;
				for (int i = 0; i < cb.text_fragments.size(); i++) {
					TextFragment &f = cb.text_fragments.write[i];
					const Vector2 d = delta_for(f.baseline);
					f.rect.position += d;
					f.baseline += d.y;
					un.v.push_back(d);
					u = have ? u.merge(f.rect) : f.rect;
					have = true;
				}
				for (int i = 0; i < cb.hidden_text.size(); i++) {
					Rect2 &hr = cb.hidden_text.write[i].rect;
					hr.position += delta_for(hr.position.y + hr.size.y * 0.5f);
				}
				if (have) {
					cb.border_rect = u;
					if (p_note && journal) {
						journal->push_back(un);
					}
				}
			} else if (cb.type == BOX_INLINE) {
				Rect2 u;
				bool have = false;
				McUndo un;
				un.kind = McUndo::INLINE;
				un.box = c;
				for (int i = 0; i < cb.inline_fragments.size(); i++) {
					InlineFragment &f = cb.inline_fragments.write[i];
					const Vector2 d = delta_for(f.border_rect.position.y + f.border_rect.size.y * 0.5f);
					f.border_rect.position += d;
					un.v.push_back(d);
					u = have ? u.merge(f.border_rect) : f.border_rect;
					have = true;
				}
				if (have) {
					cb.border_rect = u;
					if (p_note && journal) {
						journal->push_back(un);
					}
				}
				move_inline_content(p_ifc, p_line_top, p_deltas, c, p_note);
			} else {
				const Vector2 d = delta_for(cb.border_rect.position.y + cb.border_rect.size.y * 0.5f);
				ctx.shift_subtree(c, d, false);
				if (p_note) {
					note_shift(c, d);
				}
			}
		}
	}

	void shift_baseline(float &r_baseline) {
		if (!Math::is_nan(r_baseline)) {
			r_baseline += delta(col_of(r_baseline)).y;
		}
	}

	void place(BoxId p_id) {
		Rect2 uni;
		Box &bx = ctx.b(p_id);
		const float top = bx.border_rect.position.y;
		const float h = bx.border_rect.size.y;
		const int k0 = col_of(top);
		const int k1 = h > MC_EPS ? MAX(k0, col_of(top + h - 3.0f * MC_EPS)) : k0;
		if (k0 == k1 || monolithic(p_id)) {
			ctx.shift_subtree(p_id, delta(k0), false);
			note_shift(p_id, delta(k0));
			return;
		}
		// The block spans a break: one rectangle per column, and what is inside goes where it starts.
		const Rect2 whole = bx.border_rect;
		Vector<InlineFragment> frags;
		for (int k = k0; k <= k1; k++) {
			InlineFragment f;
			const Vector2 d = delta(k);
			// A piece that carries on from the column before starts at the column's top, below the edges its cloned ancestors repeat there
			// (the content's own shift, delta(), counts the edges of all of them); one that carries on past this column stops above the
			// edges its cloned ancestors repeat at the bottom.
			float anc_top, anc_bottom;
			clone_ancestor_edges(p_id, k, anc_top, anc_bottom);
			const float t = k == k0 ? top + d.y : (*starts)[k] + d.y - (*tops)[k] + anc_top;
			const float col_bottom = column_bottom(k);
			float bot = k == k1 ? top + h + d.y : MAX(col_bottom - anc_bottom, t);
			if (k == k1 && bot > col_bottom + MC_EPS && bot - col_bottom <= trail_slack + MC_EPS && t < col_bottom) {
				bot = col_bottom;
			}
			f.border_rect = Rect2(whole.position.x + d.x, t, whole.size.x, MAX(0.0f, bot - t));
			f.first = k == k0;
			f.last = k == k1;
			uni = frags.is_empty() ? f.border_rect : uni.merge(f.border_rect);
			frags.push_back(f);
		}
		if (bx.has_inline_children) {
			LocalVector<float> line_top;
			LocalVector<Vector2> deltas;
			for (int i = 0; i < (int)bx.lines.size(); i++) {
				line_top.push_back(bx.lines[i].rect.position.y);
				deltas.push_back(delta(col_of(bx.lines[i].rect.position.y)));
			}
			for (int i = 0; i < (int)bx.lines.size(); i++) {
				shift_line_box(bx, i, deltas[i]);
			}
			if (journal) {
				McUndo un;
				un.kind = McUndo::LINES;
				un.box = p_id;
				un.v = deltas;
				journal->push_back(un);
			}
			move_inline_content(p_id, line_top, deltas, p_id, true);
		} else {
			for (BoxId c = bx.first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
				place(c);
			}
		}
		Box &after = ctx.b(p_id);
		const float fb0 = after.first_baseline, lb0 = after.last_baseline;
		shift_baseline(after.first_baseline);
		shift_baseline(after.last_baseline);
		if (after.style && (after.style->display == DISPLAY_TABLE_ROW_GROUP || after.style->display == DISPLAY_TABLE_HEADER_GROUP || after.style->display == DISPLAY_TABLE_FOOTER_GROUP)) {
			// A row group cut between two rows ends with its last row (and the spacing under it) in a column; only a cut through a row
			// goes on to the column's end.
			for (int fi = 0; fi + 1 < frags.size(); fi++) {
				float row_bottom = frags[fi].border_rect.position.y;
				bool cut_through = false;
				for (BoxId c = after.first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
					const Box &cb = ctx.b(c);
					const Vector<InlineFragment> &cf = cb.block_fragments;
					Rect2 piece = cb.border_rect;
					if (cf.size() > 0) {
						// The pieces of a row cut here carry on in the next column.
						piece = Rect2();
						bool found = false;
						for (int pj = 0; pj < cf.size(); pj++) {
							if (Math::abs(cf[pj].border_rect.position.x - frags[fi].border_rect.position.x) < 1.0f && cf[pj].border_rect.position.y >= frags[fi].border_rect.position.y - MC_EPS && cf[pj].border_rect.position.y < frags[fi].border_rect.position.y + frags[fi].border_rect.size.y + MC_EPS) {
								piece = cf[pj].border_rect;
								found = true;
								if (!cf[pj].last) {
									cut_through = true;
								}
								break;
							}
						}
						if (!found) {
							continue;
						}
					} else if (Math::abs(piece.position.x - frags[fi].border_rect.position.x) > 1.0f || piece.position.y < frags[fi].border_rect.position.y - MC_EPS || piece.position.y > frags[fi].border_rect.position.y + frags[fi].border_rect.size.y + MC_EPS) {
						continue;
					}
					row_bottom = MAX(row_bottom, piece.position.y + piece.size.y);
				}
				if (!cut_through) {
					const float spacing = ctx.b(after.parent).style && ctx.b(after.parent).style->display == DISPLAY_TABLE && !ctx.b(after.parent).style->border_collapse ? ctx.b(after.parent).style->border_spacing_v : 0.0f;
					Rect2 &r = frags.write[fi].border_rect;
					r.size.y = MIN(r.size.y, MAX(0.0f, row_bottom + spacing - r.position.y));
				}
			}
			uni = Rect2();
			for (int fi = 0; fi < frags.size(); fi++) {
				uni = fi == 0 ? frags[fi].border_rect : uni.merge(frags[fi].border_rect);
			}
		}
		after.block_fragments = frags;
		after.border_rect = uni;
		after.anchor = uni.position;
		if (journal) {
			McUndo un;
			un.kind = McUndo::FRAG;
			un.box = p_id;
			un.r = Rect2(whole.position - uni.position, whole.size);
			un.baselines = Vector2(Math::is_nan(fb0) ? 0.0f : after.first_baseline - fb0, Math::is_nan(lb0) ? 0.0f : after.last_baseline - lb0);
			journal->push_back(un);
		}
	}
};

// Puts the content of a multicol container back as the one tall flow it was laid out in (see McUndo): the geometry the layout cache
// keeps, and the one a box that is asked for the same result again is translated from.
static void mc_undo_placement(FlowCtx &p_ctx, LocalVector<McUndo> &p_journal) {
	for (int i = (int)p_journal.size() - 1; i >= 0; i--) {
		const McUndo &u = p_journal[i];
		Box &bx = p_ctx.b(u.box);
		switch (u.kind) {
			case McUndo::SHIFT: {
				p_ctx.shift_subtree(u.box, -u.d, false);
			} break;
			case McUndo::FRAG: {
				bx.block_fragments.clear();
				bx.border_rect = Rect2(bx.border_rect.position + u.r.position, u.r.size);
				bx.anchor = bx.border_rect.position;
				if (!Math::is_nan(bx.first_baseline)) {
					bx.first_baseline -= u.baselines.x;
				}
				if (!Math::is_nan(bx.last_baseline)) {
					bx.last_baseline -= u.baselines.y;
				}
			} break;
			case McUndo::LINES: {
				for (int k = 0; k < (int)u.v.size() && k < bx.lines.size(); k++) {
					LineBox &l = bx.lines.write[k];
					l.rect.position -= u.v[k];
					l.baseline -= u.v[k].y;
				}
			} break;
			case McUndo::TEXT: {
				Rect2 un;
				bool have = false;
				for (int k = 0; k < bx.text_fragments.size(); k++) {
					TextFragment &f = bx.text_fragments.write[k];
					if (k < (int)u.v.size()) {
						f.rect.position -= u.v[k];
						f.baseline -= u.v[k].y;
					}
					un = have ? un.merge(f.rect) : f.rect;
					have = true;
				}
				if (have) {
					bx.border_rect = un;
				}
			} break;
			case McUndo::INLINE: {
				Rect2 un;
				bool have = false;
				for (int k = 0; k < bx.inline_fragments.size(); k++) {
					InlineFragment &f = bx.inline_fragments.write[k];
					if (k < (int)u.v.size()) {
						f.border_rect.position -= u.v[k];
					}
					un = have ? un.merge(f.border_rect) : f.border_rect;
					have = true;
				}
				if (have) {
					bx.border_rect = un;
				}
			} break;
			case McUndo::FIRST_LINE: {
				for (int k = 0; k < (int)u.v.size() && k < bx.inline_fragments.size(); k++) {
					bx.inline_fragments.write[k].border_rect.position -= u.v[k];
				}
			} break;
		}
	}
	p_journal.clear();
}

// Lays out the content of a multicol container in columns. Returns the content height.
float FlowCtx::layout_multicol(BoxId p_box, float p_content_left, float p_content_top, float p_content_width, float p_cb_height, float p_max_content_h, bool &r_empty) {
	MulticolState mc(*this, p_box);
	Box &bx = b(p_box);
	const ComputedStyle &s = *bx.style;
	bx.block_fragments.clear();
	bx.column_rules.clear();
	r_empty = true;

	const float W = MAX(0.0f, p_content_width);
	float gap = s.column_gap.kind == Length::FIXED ? MAX(0.0f, s.column_gap.resolve(W)) : s.font_size;
	int n;
	float cw;
	if (s.column_width.kind == Length::AUTO) {
		n = MAX(1, s.column_count);
		cw = MAX(0.0f, (W - gap * (float)(n - 1)) / (float)n);
	} else {
		const float want = MAX(1.0f / 64.0f, s.column_width.px);
		int fit = MAX(1, (int)Math::floor((W + gap) / (want + gap)));
		n = s.column_count > 0 ? MIN(s.column_count, fit) : fit;
		cw = MAX(0.0f, (W - gap * (float)(n - 1)) / (float)n);
	}
	mc.width = W;
	mc.count = n;
	mc.gap = gap;
	mc.pitch = (W + gap) / (float)n;
	mc.col_width = floor_lu(cw);
	mc.content_left = p_content_left;
	mc.rtl = s.direction == DIRECTION_RTL;
	mc.s_row_gap = s.row_gap.kind == Length::FIXED ? MAX(0.0f, s.row_gap.resolve(p_cb_height >= 0.0f ? p_cb_height : 0.0f)) : s.font_size;

	// What the last layout did to the content is taken back first: the cache keeps the geometry of a box in the one tall flow, and
	// what is inside has been moved into its columns since. (Inline content directly in the container is laid out again whole.)
	const bool saved_cache = eng.cache_enabled;
	{
		LocalVector<McUndo> *old = tree.mc_undo.getptr(p_box);
		if (old) {
			if (saved_cache && !bx.has_inline_children) {
				mc_undo_placement(*this, *old);
			}
			tree.mc_undo.erase(p_box);
		}
	}
	LocalVector<McUndo> journal;
	if (!bx.has_inline_children) {
		mc.journal = &journal;
	} else {
		eng.cache_enabled = false;
	}
	FloatContext *const saved_floats = eng.float_ctx;
	const Vector2 saved_origin = eng.float_origin;

	float cursor = p_content_top;
	float first_bl = NAN; // final positions, in the order the runs and spanners come
	float last_bl = NAN;
	float run_first_bl = NAN; // what the last layout_run() gave: natural positions
	float run_last_bl = NAN;
	struct SetOut {
		float top;
		float height;
		LocalVector<float> starts;
		int wrap_n = 0;
		float row_pitch = 0.0f;
		float col_h_full = 0.0f;
		int last_row_first = 0;
		float last_row_h = 0.0f;
	};
	LocalVector<SetOut> sets;

	auto layout_run = [&](BoxId p_first, BoxId p_last, float p_left, float p_w, float p_top, FloatContext &r_floats, BlockMargins &r_margins, bool &r_run_empty, bool p_bottom_adjoin) {
		// Lay out only the children p_first..p_last: hide the siblings around them for the duration.
		const BoxId saved_first = bx.first_child;
		const BoxId saved_next = b(p_last).next_sibling;
		bx.first_child = p_first;
		b(p_last).next_sibling = INVALID_BOX;
		eng.float_ctx = &r_floats;
		eng.float_origin = Vector2();
		const float h = layout_block_children(p_box, p_left, p_top, p_w, p_cb_height, false, p_bottom_adjoin, r_margins, r_run_empty);
		Box &x = b(p_box);
		run_first_bl = x.first_baseline;
		run_last_bl = x.last_baseline;
		x.first_child = saved_first;
		b(p_last).next_sibling = saved_next;
		return h;
	};

	if (bx.has_inline_children) {
		// Inline content directly in the container: one run, the lines are the flow.
		FloatContext fc;
		eng.float_ctx = &fc;
		eng.float_origin = Vector2();
		eng.layout_inline_content(p_box, mc.col_width, p_cb_height);
		Box &x = b(p_box);
		float end = p_content_top;
		if (!x.lines.is_empty()) {
			end = x.lines[x.lines.size() - 1].rect.position.y + x.lines[x.lines.size() - 1].rect.size.y;
			first_bl = x.lines[0].baseline;
			last_bl = x.lines[x.lines.size() - 1].baseline;
			r_empty = false;
		}
		if (!fc.floats.is_empty()) {
			end = MAX(end, fc.max_bottom());
		}
		LocalVector<McCandidate> cands;
		mc.collect(p_box, false, cands, true);
		float avail = INFINITY;
		if (p_cb_height >= 0.0f) {
			avail = p_cb_height;
		} else if (p_max_content_h >= 0.0f) {
			avail = p_max_content_h;
		}
		McFill fill;
		const float hcol = mc.arrange(s, cands, p_content_top, end, 0.0f, avail, true, fill);
		// The lines and everything in them go to their columns.
		Box &xb = b(p_box);
		LocalVector<float> line_top;
		LocalVector<Vector2> deltas;
		for (int i = 0; i < (int)xb.lines.size(); i++) {
			line_top.push_back(xb.lines[i].rect.position.y);
			deltas.push_back(mc.delta(mc.col_of(xb.lines[i].rect.position.y)));
		}
		for (int i = 0; i < (int)xb.lines.size(); i++) {
			mc.shift_line_box(xb, i, deltas[i]);
		}
		mc.move_inline_content(p_box, line_top, deltas, p_box);
		SetOut so;
		so.top = p_content_top;
		so.height = hcol;
		so.starts = fill.starts;
		mc.save_rows(so);
		sets.push_back(so);
		cursor = p_content_top + hcol;
		if (!Math::is_nan(first_bl)) {
			xb.first_baseline = first_bl + mc.delta(mc.col_of(first_bl)).y;
		}
		if (!Math::is_nan(last_bl)) {
			xb.last_baseline = last_bl + mc.delta(mc.col_of(last_bl)).y;
		}
	} else {
		BoxId c = bx.first_child;
		while (c != INVALID_BOX) {
			if (UpdateBudget::exceeded()) {
				break;
			}
			const bool spans = b(c).style && b(c).style->column_span == 1 && !b(c).inline_level && !is_out_of_flow(c) && !is_float(c) && !is_outside_marker(c) && b(c).type != BOX_TEXT;
			if (spans) {
				FloatContext fc;
				BlockMargins m;
				bool run_empty = true;
				const float h = layout_run(c, c, p_content_left, W, cursor, fc, m, run_empty, false);
				if (Math::is_nan(first_bl)) {
					first_bl = run_first_bl;
				}
				if (!Math::is_nan(run_last_bl)) {
					last_bl = run_last_bl;
				}
				cursor += h;
				r_empty = false;
				c = b(c).next_sibling;
				continue;
			}
			// A run of children up to the next spanner.
			BoxId last = c;
			for (BoxId k = b(c).next_sibling; k != INVALID_BOX; k = b(k).next_sibling) {
				const bool ks = b(k).style && b(k).style->column_span == 1 && !b(k).inline_level && !is_out_of_flow(k) && !is_float(k) && !is_outside_marker(k) && b(k).type != BOX_TEXT;
				if (ks) {
					break;
				}
				last = k;
			}
			const BoxId after = b(last).next_sibling;
			FloatContext fc;
			BlockMargins m;
			bool run_empty = true;
			const float y0 = cursor;
			float h = 0.0f, end = 0.0f;
			McFill fill;
			float hcol = 0.0f;
			// The run is laid out, cut into columns, and laid out again once if the cuts went through table rows (their cells then align to the top).
			// The marks of the last layout are cleared first, so an incremental layout starts where a layout from scratch does.
			mc.mark_cut_rows(c, last, LocalVector<float>());
			for (int pass = 0; pass < 2; pass++) {
				fc = FloatContext();
				m = BlockMargins();
				run_empty = true;
				h = layout_run(c, last, p_content_left, mc.col_width, y0, fc, m, run_empty, true);
				end = y0 + h;
				if (!fc.floats.is_empty()) {
					end = MAX(end, fc.max_bottom());
				}
				mc.trail_slack = MIN(mc.trailing_spacing(last), MAX(0.0f, end - y0));
				end -= mc.trail_slack;
				LocalVector<McCandidate> cands;
				mc.collect_sequence(c, last, false, cands);
				float avail = INFINITY;
				if (p_cb_height >= 0.0f) {
					avail = MAX(0.0f, p_cb_height - (y0 - p_content_top));
				} else if (p_max_content_h >= 0.0f) {
					avail = MAX(0.0f, p_max_content_h - (y0 - p_content_top));
				}
				fill = McFill();
				hcol = mc.arrange(s, cands, y0, end, MAX(0.0f, m.bottom.value()), avail, after == INVALID_BOX, fill);
				if (!mc.mark_cut_rows(c, last, fill.starts) || pass == 1) {
					break;
				}
			}
			for (BoxId k = c;; k = b(k).next_sibling) {
				mc.place(k);
				if (k == last) {
					break;
				}
			}
			SetOut so;
			so.top = y0;
			so.height = hcol;
			so.starts = fill.starts;
			mc.save_rows(so);
			sets.push_back(so);
			cursor = y0 + hcol;
			if (!run_empty) {
				r_empty = false;
			}
			// The baselines layout_run() gave were taken before the run moved into its columns.
			if (Math::is_nan(first_bl) && !Math::is_nan(run_first_bl)) {
				first_bl = run_first_bl + mc.delta(mc.col_of(run_first_bl)).y;
			}
			if (!Math::is_nan(run_last_bl)) {
				last_bl = run_last_bl + mc.delta(mc.col_of(run_last_bl)).y;
			}
			c = after;
		}
		Box &xb = b(p_box);
		xb.first_baseline = first_bl;
		xb.last_baseline = last_bl;
	}

	eng.cache_enabled = saved_cache;
	eng.float_ctx = saved_floats;
	eng.float_origin = saved_origin;
	if (!journal.is_empty()) {
		tree.mc_undo.insert(p_box, journal);
	}

	// Column rules: between each two filled columns of a set, in the middle of the gap.
	Box &xb = b(p_box);
	if (s.column_rule_style != BORDER_NONE && s.column_rule_style != BORDER_HIDDEN && s.column_rule_width > 0.0f) {
		const float rw = s.column_rule_width;
		for (uint32_t i = 0; i < sets.size(); i++) {
			const SetOut &so = sets[i];
			for (uint32_t k = 1; k < so.starts.size(); k++) {
				int col = (int)k;
				float top = so.top;
				float height = so.height;
				if (so.wrap_n > 0) {
					col = (int)k % so.wrap_n;
					if (col == 0) {
						continue; // the first column of a row has no rule before it
					}
					top += (float)((int)k / so.wrap_n) * so.row_pitch;
					height = (int)k >= so.last_row_first ? so.last_row_h : so.col_h_full;
				}
				float cx;
				if (mc.rtl) {
					cx = p_content_left + mc.dx(col) + mc.col_width + gap * 0.5f;
				} else {
					cx = p_content_left + mc.dx(col) - gap * 0.5f;
				}
				xb.column_rules.push_back(Rect2(cx - rw * 0.5f, top, rw, height));
			}
		}
	}
	return MAX(0.0f, cursor - p_content_top);
}

} // namespace HtmlUI
