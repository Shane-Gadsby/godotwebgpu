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
//      boxes, flex and grid containers, tables, scroll containers, floats, nested multicol containers, inline-blocks) stay whole.
//
// Differences from Chrome that remain: flex, grid and table containers and nested multicol containers are not cut across
// columns (they move whole to the next column when they do not fit), and `column-span: all` only applies to children of the
// multicol container, not to deeper descendants.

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
};

struct McFill {
	LocalVector<float> starts; // natural y where each column starts
	LocalVector<float> ends; // natural bottom of the content of each column but the last
	float shortage = INFINITY; // the least extra height that changes what some column holds
	bool overflowed = false; // a column holds something taller than itself
	bool imperfect = false; // a column ends at a break that violates an avoid, orphans or widows
};

void mc_fill(const LocalVector<McCandidate> &p_cands, float p_y0, float p_end, float p_height, McFill &r_out) {
	r_out.starts.clear();
	r_out.ends.clear();
	r_out.shortage = INFINITY;
	r_out.overflowed = false;
	r_out.imperfect = false;
	r_out.starts.push_back(p_y0);
	float s = p_y0;
	uint32_t ci = 0;
	for (int guard = 0; guard < 200000; guard++) {
		const float limit = p_height == INFINITY ? INFINITY : s + p_height;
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
			if (k.prev_end > limit + MC_EPS) {
				nonfit = k.prev_end - limit;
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
				if (limit < k.y - MC_EPS && limit > s + MC_EPS) {
					if (kind >= best_kind) {
						best = (int)i;
						best_kind = kind;
						cont_at = limit;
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
		if (forced) {
			next_start = p_cands[pick].start;
			prev_end = p_cands[pick].prev_end;
			ci = (uint32_t)pick + 1; // this cut is used up: the margin a forced break keeps puts the next column before it
		} else if (p_end <= limit + MC_EPS) {
			break; // the rest fits
		} else if (best >= 0) {
			if (best_kind == MC_ORPHANS || best_kind == MC_AVOID) {
				r_out.imperfect = true;
			}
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
		s = next_start;
		if (UpdateBudget::exceeded()) {
			break;
		}
	}
}

// The column height that balances the content of p_y0..p_end over p_count columns, within p_limit.
float mc_balance(const LocalVector<McCandidate> &p_cands, float p_y0, float p_end, float p_trailing_margin, int p_count, float p_limit, McFill &r_out) {
	// Chrome's first guess counts the margin after the last block too (it takes no room in a column).
	float h = ceil_lu(MAX(0.0f, p_end + p_trailing_margin - p_y0) / (float)p_count);
	if (h > p_limit) {
		h = p_limit;
	}
	for (int iter = 0; iter < 400; iter++) {
		mc_fill(p_cands, p_y0, p_end, h, r_out);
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
	float set_top = 0.0f;
	float set_height = 0.0f;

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
	Vector2 delta(int p_k) const { return Vector2(dx(p_k), set_top - (*starts)[p_k]); }

	// ---- Where the flow may be cut ----

	static bool is_avoid(uint8_t p_v) { return p_v == BREAK_AVOID || p_v == BREAK_AVOID_COLUMN; }
	static bool is_forced(uint8_t p_v) { return p_v == BREAK_COLUMN; }

	bool monolithic(BoxId p_id) {
		const Box &bx = ctx.b(p_id);
		if (bx.type != BOX_BLOCK_CONTAINER || bx.inline_level || !bx.style) {
			return true;
		}
		const ComputedStyle &s = *bx.style;
		if (s.float_side != 0 || s.is_scroll_container() || s.is_multicol() || (s.size_contained_axes() & CONTAINER_AXIS_BLOCK) || ctx.is_table_box(p_id)) {
			return true;
		}
		return false;
	}

	bool in_flow_block(BoxId p_id) {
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
			if (monolithic(p_id) || bx.has_inline_children) {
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

	// The cuts inside the block p_id. p_root: the multicol container itself, which is not atomic to its own content.
	void collect(BoxId p_id, bool p_avoid, LocalVector<McCandidate> &r_out, bool p_root = false) {
		if (UpdateBudget::exceeded() || (!p_root && monolithic(p_id))) {
			return;
		}
		Box &bx = ctx.b(p_id);
		const ComputedStyle &s = *bx.style;
		const bool avoid = p_avoid || (!p_root && is_avoid(s.break_inside));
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
		const bool sized = !p_root && (s.height.kind == Length::FIXED || (s.min_height.kind == Length::FIXED && s.min_height.px > 0.0f));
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
	void move_inline_content(BoxId p_ifc, const LocalVector<float> &p_line_top, const LocalVector<Vector2> &p_deltas, BoxId p_parent) {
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
			for (int i = 0; i < ctx.b(p_ifc).inline_fragments.size(); i++) {
				InlineFragment &f = ctx.b(p_ifc).inline_fragments.write[i];
				f.border_rect.position += delta_for(f.border_rect.position.y + f.border_rect.size.y * 0.5f);
			}
		}
		for (BoxId c = ctx.b(p_parent).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
			Box &cb = ctx.b(c);
			if (cb.type == BOX_TEXT) {
				Rect2 u;
				bool have = false;
				for (int i = 0; i < cb.text_fragments.size(); i++) {
					TextFragment &f = cb.text_fragments.write[i];
					const Vector2 d = delta_for(f.baseline);
					f.rect.position += d;
					f.baseline += d.y;
					u = have ? u.merge(f.rect) : f.rect;
					have = true;
				}
				if (have) {
					cb.border_rect = u;
				}
			} else if (cb.type == BOX_INLINE) {
				Rect2 u;
				bool have = false;
				for (int i = 0; i < cb.inline_fragments.size(); i++) {
					InlineFragment &f = cb.inline_fragments.write[i];
					const Vector2 d = delta_for(f.border_rect.position.y + f.border_rect.size.y * 0.5f);
					f.border_rect.position += d;
					u = have ? u.merge(f.border_rect) : f.border_rect;
					have = true;
				}
				if (have) {
					cb.border_rect = u;
				}
				move_inline_content(p_ifc, p_line_top, p_deltas, c);
			} else {
				const Vector2 d = delta_for(cb.border_rect.position.y + cb.border_rect.size.y * 0.5f);
				ctx.shift_subtree(c, d, false);
			}
		}
	}

	void shift_baseline(float &r_baseline) {
		if (!Math::is_nan(r_baseline)) {
			r_baseline += delta(col_of(r_baseline)).y;
		}
	}

	void place(BoxId p_id) {
		Box &bx = ctx.b(p_id);
		const float top = bx.border_rect.position.y;
		const float h = bx.border_rect.size.y;
		const int k0 = col_of(top);
		const int k1 = h > MC_EPS ? MAX(k0, col_of(top + h - 3.0f * MC_EPS)) : k0;
		if (k0 == k1 || monolithic(p_id)) {
			ctx.shift_subtree(p_id, delta(k0), false);
			return;
		}
		// The block spans a break: one rectangle per column, and what is inside goes where it starts.
		const Rect2 whole = bx.border_rect;
		Vector<InlineFragment> frags;
		const float col_bottom = set_top + set_height;
		Rect2 uni;
		for (int k = k0; k <= k1; k++) {
			InlineFragment f;
			const Vector2 d = delta(k);
			const float t_nat = k == k0 ? top : (*starts)[k];
			const float t = t_nat + d.y;
			const float bot = k == k1 ? top + h + d.y : MAX(col_bottom, t);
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
			move_inline_content(p_id, line_top, deltas, p_id);
		} else {
			for (BoxId c = bx.first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
				place(c);
			}
		}
		Box &after = ctx.b(p_id);
		shift_baseline(after.first_baseline);
		shift_baseline(after.last_baseline);
		after.block_fragments = frags;
		after.border_rect = uni;
		after.anchor = uni.position;
	}
};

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

	const bool saved_cache = eng.cache_enabled;
	eng.cache_enabled = false; // what is inside is moved after it is laid out: it is never the geometry a cache could keep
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
		float hcol;
		const bool balance = s.column_fill == 0;
		if (balance) {
			hcol = mc_balance(cands, p_content_top, end, 0.0f, n, avail, fill);
		} else {
			hcol = avail;
			mc_fill(cands, p_content_top, end, hcol, fill);
		}
		if (hcol == INFINITY) {
			hcol = 0.0f;
			for (uint32_t k = 0; k < fill.starts.size(); k++) {
				const float e = k < fill.ends.size() ? fill.ends[k] : end;
				hcol = MAX(hcol, e - fill.starts[k]);
			}
		}
		mc.starts = &fill.starts;
		mc.set_top = p_content_top;
		mc.set_height = hcol;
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
			const float h = layout_run(c, last, p_content_left, mc.col_width, y0, fc, m, run_empty, true);
			float end = y0 + h;
			if (!fc.floats.is_empty()) {
				end = MAX(end, fc.max_bottom());
			}
			LocalVector<McCandidate> cands;
			mc.collect_sequence(c, last, false, cands);
			float avail = INFINITY;
			if (p_cb_height >= 0.0f) {
				avail = MAX(0.0f, p_cb_height - (y0 - p_content_top));
			} else if (p_max_content_h >= 0.0f) {
				avail = MAX(0.0f, p_max_content_h - (y0 - p_content_top));
			}
			McFill fill;
			float hcol;
			if (s.column_fill == 0) {
				hcol = mc_balance(cands, y0, end, MAX(0.0f, m.bottom.value()), n, avail, fill);
			} else {
				hcol = avail;
				mc_fill(cands, y0, end, hcol, fill);
			}
			if (hcol == INFINITY) {
				hcol = 0.0f;
				for (uint32_t k = 0; k < fill.starts.size(); k++) {
					const float e = k < fill.ends.size() ? fill.ends[k] : end;
					hcol = MAX(hcol, e - fill.starts[k]);
				}
			}
			mc.starts = &fill.starts;
			mc.set_top = y0;
			mc.set_height = hcol;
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

	// Column rules: between each two filled columns of a set, in the middle of the gap.
	Box &xb = b(p_box);
	if (s.column_rule_style != BORDER_NONE && s.column_rule_style != BORDER_HIDDEN && s.column_rule_width > 0.0f) {
		const float rw = s.column_rule_width;
		for (uint32_t i = 0; i < sets.size(); i++) {
			for (uint32_t k = 1; k < sets[i].starts.size(); k++) {
				float cx;
				if (mc.rtl) {
					cx = p_content_left + mc.dx((int)k) + mc.col_width + gap * 0.5f;
				} else {
					cx = p_content_left + mc.dx((int)k) - gap * 0.5f;
				}
				xb.column_rules.push_back(Rect2(cx - rw * 0.5f, sets[i].top, rw, sets[i].height));
			}
		}
	}
	return MAX(0.0f, cursor - p_content_top);
}

} // namespace HtmlUI
