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
#include "layout_work_stats.h"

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
// Differences from Chrome that remain: a `thead` and `tfoot` are not repeated in each column (Chrome 159 does not either), and the cells of
// a table row are cut once for all of them, where Chrome fragments each on its own (the items of a flex or grid line are cut each on its
// own, McBand). A `column-span: all` below the container's children splits the boxes between them in two (split_apply(), below).

namespace HtmlUI {

namespace {

constexpr float MC_EPS = 0.02f;

// How good a place to cut is, as Blink ranks them: a perfect break, then one that violates a break-avoid, then one that
// leaves fewer lines than `widows` for the next column, then one that leaves fewer than `orphans` in this one. Balanced
// columns grow until they need neither an avoid nor an orphans violation (a widows violation is accepted).
enum McAppeal : uint8_t {
	MC_LAST_RESORT = 0, // between a box's content and its block-end border and padding (Blink: kBreakAppealLastResort)
	MC_ORPHANS = 1,
	MC_WIDOWS = 2,
	MC_AVOID = 3,
	MC_PERFECT = 4,
};

// A cut between two lines of a paragraph: which, and how many lines precede it, for orphans and widows.
struct McLineRef {
	const Vector<LineBox> *lines = nullptr;
	int line_idx = 0;
	int orphans = 2;
	int widows = 2;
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
	Vector<McLineRef> more_lines; // the same cut is also one between the lines of other paragraphs (side by side in a band)
	bool forced = false;
	bool trail = false; // the cut between a box's last content and its block-end border and padding (MC_LAST_RESORT)
	bool continuous = false; // free space from prev_end to y: the column may end anywhere in it
	int band = -1; // not a cut: the place where the items of a band begin, cut each on its own (McBand); y and prev_end are the band's top
	// box-decoration-break: clone on the blocks this cut passes through: the block-end edges the column spends under the content that
	// stays (they are repeated there) and the block-start edges it spends above the content that follows, in the next column.
	float res_bottom = 0.0f;
	float res_top = 0.0f;
};

// The items of a flex or grid line that sit side by side, each cut on its own: Chrome fragments every item at its own best break (a forced
// break inside one of them, its widows and orphans do not move the others).
struct McBandItem {
	BoxId id = INVALID_BOX;
	LocalVector<McCandidate> cands; // the cuts inside the item, none in the space it is stretched into past its content
	float top = 0.0f;
	float end = 0.0f; // where the item's content (and its end edges) ends: the item needs columns up to there
	float nat_bottom = 0.0f; // its border box's bottom: further than end when the item is stretched to the line
};

struct McBand {
	BoxId container = INVALID_BOX;
	float top = 0.0f;
	float bottom = 0.0f; // the lowest end of an item's content
	bool forced = false; // an item has a forced break inside it
	LocalVector<McBandItem> items;
};

// Where each item of a band starts in each column the band is cut over (see mc_fill()).
struct McBandRun {
	int band = 0;
	int first_col = 0;
	LocalVector<LocalVector<float>> starts; // per item: natural y where it starts in column first_col + j; INFINITY once it has ended
};

// A band ends in less flow than it took when its items are cut apart: what comes after it is `amount` higher than it was laid out, from y `at` on.
struct McShrink {
	float at = 0.0f;
	float amount = 0.0f;
	int band = 0;
};

struct McFill {
	LocalVector<McBandRun> band_runs;
	LocalVector<McShrink> shrinks;
	float last_shr = 0.0f; // what the last column gets back from the bands that end in it
	LocalVector<float> starts; // natural y where each column starts
	LocalVector<float> ends; // natural bottom of the content of each column but the last
	LocalVector<float> tops; // per column: the repeated block-start edges it holds above its content (0 for the first)
	LocalVector<float> bots; // per column but the last: the repeated block-end edges it holds under its content
	float shortage = INFINITY; // the least extra height that changes what some column holds
	bool overflowed = false; // a column holds something taller than itself
	bool imperfect = false; // a column ends at a break that violates an avoid, orphans or widows
};

// What a block that a `column-span: all` descendant splits has had laid out so far (one entry per box while its parts are laid out): its
// pieces, and the block-start edges of the first part, which the last part's layout has to give back to the box.
struct McSplitAcc {
	Vector<InlineFragment> frags;
	float top_margin = 0.0f;
	float top_padding = 0.0f;
	float top_border = 0.0f;
	bool have_top = false;
};

// How good a cut between two lines of a paragraph is: p_in_column lines of its p_total precede it in this column (p_idx in all). Fewer
// than `orphans` is an orphans violation. Fewer than `widows` left for the next column is a widows violation, unless the column has no
// more than `orphans` lines: Blink moves lines from the column to the next to give it enough, but never below `orphans`, so the cut
// after exactly that many is the best there is (a paragraph of three lines with 2 and 2 is cut after the second, one of five with 3
// and 3 after the third), and the cuts after more lines are worse than it.
int mc_line_kind(int p_kind, int p_total, int p_in_column, int p_idx, int p_orphans, int p_widows) {
	if (p_in_column < p_orphans) {
		return MIN(p_kind, (int)MC_ORPHANS);
	}
	if (p_total - p_idx < p_widows && p_in_column > p_orphans) {
		return MIN(p_kind, (int)MC_WIDOWS);
	}
	return p_kind;
}

// What picking the cut that ends one column found (mc_decide()).
struct McDecision {
	bool cut = false; // a cut was chosen; otherwise the flow ends here (the rest fits, or there is nothing to cut at)
	bool forced = false;
	bool band = false; // the cut is the one made inside a band of side by side items
	int chosen = -1;
	float next_start = 0.0f;
	float prev_end = 0.0f;
	int kind = MC_PERFECT;
	bool imperfect = false; // the cut violates an avoid or orphans
	bool overflowed = false;
	float overflow_shortage = INFINITY; // how much more height would let a column hold what overflows it
	float nonfit = INFINITY; // how much more height would let the next candidate that does not fit stay in the column
	uint32_t band_marker = 0;
};

// What the items of a band make of one column (see mc_fill()).
struct McBandEval {
	bool cut = false;
	bool forced = false;
	int kind = MC_PERFECT;
	float next_start = 0.0f;
	float prev_end = 0.0f;
};

struct McNoBandHook {
	McBandEval operator()(int, float, float) const { return McBandEval(); }
};

// Picks how the column that starts at p_s and ends at p_limit is cut, among the candidates from r_ci on (r_ci moves past what is used
// up). p_end is where the flow ends. p_hook(band, s, limit) says what the items of a band that the column reaches make of it.
template <class Hook>
void mc_decide(const LocalVector<McCandidate> &p_cands, uint32_t &r_ci, float p_s, float p_limit, float p_end, McDecision &r_d, Hook &p_hook, const LocalVector<McBand> *p_bands) {
	const float s = p_s;
	const float limit = p_limit;
	uint32_t ci = r_ci;
	r_d = McDecision();
	while (ci < p_cands.size() && p_cands[ci].y <= s + MC_EPS && (p_cands[ci].band < 0 || (*p_bands)[p_cands[ci].band].bottom <= s + MC_EPS)) {
		ci++;
	}
	// When what does not fit is only the block-end border and padding of boxes (the last cut that fits is the one before them), Blink looks
	// for a better cut inside those boxes among the ones their own layout found, and a paragraph that goes on from the previous column has
	// none (it takes no early break between its lines): the border and padding then go to the next column alone.
	bool trail_only = false;
	if (p_end > limit + MC_EPS) {
		int last_fit = -1;
		for (uint32_t i = ci; i < p_cands.size(); i++) {
			if (p_cands[i].prev_end + p_cands[i].res_bottom > limit + MC_EPS) {
				break;
			}
			last_fit = (int)i;
		}
		trail_only = last_fit >= 0 && p_cands[last_fit].trail;
	}
	int pick = -1;
	int best = -1;
	int best_kind = -1;
	int best_remaining = 0;
	bool forced = false;
	float cont_at = NAN; // a break inside a free region
	const Vector<LineBox> *cached_lines = nullptr;
	int cached_first = 0;
	bool cached_overflows = false;
	int cached_fit_lines = 0;
	float nonfit = INFINITY;
	McBandEval band_eval;
	McBandEval best_band;
	for (uint32_t i = ci; i < p_cands.size(); i++) {
		const McCandidate &k = p_cands[i];
		if (k.prev_end + k.res_bottom > limit + MC_EPS) {
			nonfit = k.prev_end + k.res_bottom - limit;
			break;
		}
		if (k.band >= 0) {
			// Side by side items, each cut on its own: the band may be passed whole (it ends in this column, no item has a forced break
			// that the column reaches) or ask for a cut of its own.
			const McBand &bd = (*p_bands)[k.band];
			if (bd.bottom <= limit + MC_EPS && !bd.forced) {
				continue;
			}
			band_eval = p_hook(k.band, s, limit);
			if (!band_eval.cut) {
				continue;
			}
			if (band_eval.forced) {
				pick = (int)i;
				forced = true;
				best_band = band_eval;
				r_d.band = true;
				break;
			}
			if (band_eval.kind > best_kind || (band_eval.kind == best_kind && band_eval.kind != MC_WIDOWS)) {
				best = (int)i;
				best_kind = band_eval.kind;
				best_remaining = 0;
				cont_at = NAN;
				best_band = band_eval;
			}
			continue;
		}
		int kind = k.kind;
		if (k.lines) {
			if (cached_lines != k.lines) {
				cached_lines = k.lines;
				cached_first = 0;
				while (cached_first < k.lines->size() && (*k.lines)[cached_first].rect.position.y < s - MC_EPS) {
					cached_first++;
				}
				// How many of the paragraph's lines this column holds, when the paragraph runs out of room in it.
				cached_overflows = false;
				cached_fit_lines = 0;
				uint32_t last_j = i;
				for (uint32_t j = i; j < p_cands.size() && p_cands[j].lines == k.lines; j++) {
					if (p_cands[j].prev_end + p_cands[j].res_bottom > limit + MC_EPS) {
						cached_overflows = true;
						break;
					}
					cached_fit_lines = p_cands[j].line_idx - cached_first;
					last_j = j;
				}
				if (!cached_overflows && k.lines->size() > 0) {
					// Every cut fits: the paragraph still overflows when its last line does not.
					const LineBox &last = (*k.lines)[k.lines->size() - 1];
					if (last.rect.position.y + last.rect.size.y + p_cands[last_j].res_bottom > limit + MC_EPS && last.rect.position.y >= s - MC_EPS) {
						cached_overflows = true;
					}
				}
			}
			int trail_kind = MC_PERFECT;
			if (trail_only && !cached_overflows && k.more_lines.size() == 0) {
				if (cached_first > 0) {
					continue;
				}
				// A paragraph that fits whole offers one cut between its lines (Blink, UpdateEarlyBreakBetweenLines()): after `orphans` lines
				// or leaving `widows`, whichever is later; when it has fewer lines than both need, before its last line, as a violation.
				const int lc = k.lines->size();
				int at = MAX(lc - k.widows, MIN(lc - 1, k.orphans));
				if (at < k.orphans || lc - at < k.widows) {
					at = lc - 1;
					trail_kind = MC_WIDOWS; // (a violation, but one Blink takes without stretching balanced columns: no space shortage is reported for it)
				}
				if (k.line_idx != at) {
					continue;
				}
			}
			// Side by side paragraphs (a band) are cut together at one place; Chrome cuts each on its own, so one that would be left
			// with too few lines for the next column gives up some of its own, which this cannot say: widows are left out there.
			const bool shared = k.more_lines.size() > 0;
			kind = trail_kind != MC_PERFECT ? MIN(kind, trail_kind) : mc_line_kind(kind, k.lines->size(), k.line_idx - cached_first, k.line_idx, k.orphans, shared ? 0 : k.widows);
			if (cached_overflows && !shared) {
				// A column that cannot hold the lines Blink asks of it (orphans, and for a column that follows a cut also widows: block_layout_algorithm.cc
				// BreakBeforeChildIfNeeded()) takes what fits and counts it a violation, which stretches balanced columns.
				const int min_lines = cached_first == 0 ? k.orphans : MAX(k.orphans, k.widows);
				if (cached_fit_lines < min_lines) {
					kind = MIN(kind, (int)MC_ORPHANS);
				}
			}
			for (int q = 0; q < k.more_lines.size(); q++) {
				const McLineRef &ref = k.more_lines[q];
				int first = 0;
				while (first < ref.lines->size() && (*ref.lines)[first].rect.position.y < s - MC_EPS) {
					first++;
				}
				kind = mc_line_kind(kind, ref.lines->size(), ref.line_idx - first, ref.line_idx, ref.orphans, 0);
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
	r_d.nonfit = nonfit;
	if (forced) {
		r_d.cut = true;
		r_d.forced = true;
		r_d.chosen = pick;
		if (p_cands[pick].band >= 0) {
			r_d.band = true;
			r_d.next_start = best_band.next_start;
			r_d.prev_end = best_band.prev_end;
		} else {
			r_d.next_start = p_cands[pick].start;
			r_d.prev_end = p_cands[pick].prev_end;
		}
		r_d.band_marker = (uint32_t)pick;
		ci = (uint32_t)pick + 1; // this cut is used up: the margin a forced break keeps puts the next column before it
	} else if (p_end <= limit + MC_EPS) {
		r_ci = ci;
		return; // the rest fits
	} else if (best >= 0) {
		r_d.cut = true;
		if (best_kind == MC_LAST_RESORT || best_kind == MC_ORPHANS || best_kind == MC_AVOID) {
			r_d.imperfect = true;
		}
		r_d.chosen = best;
		r_d.kind = best_kind;
		if (p_cands[best].band >= 0) {
			r_d.band = true;
			r_d.band_marker = (uint32_t)best;
			r_d.next_start = best_band.next_start;
			r_d.prev_end = best_band.prev_end;
			ci = (uint32_t)best + 1;
		} else if (!Math::is_nan(cont_at)) {
			r_d.next_start = cont_at;
			r_d.prev_end = cont_at;
		} else {
			r_d.next_start = p_cands[best].start;
			r_d.prev_end = p_cands[best].prev_end;
			ci = (uint32_t)best + 1;
		}
	} else if (ci < p_cands.size() && [&]() {
				   // (a band's marker is no place to cut)
				   while (ci < p_cands.size() && p_cands[ci].band >= 0) {
					   ci++;
				   }
				   return ci < p_cands.size();
			   }()) {
		// Nothing fits: the column overflows up to the first place it may end.
		const McCandidate &k = p_cands[ci];
		r_d.cut = true;
		r_d.overflowed = true;
		r_d.chosen = (int)ci;
		r_d.next_start = k.continuous ? k.y : k.start;
		r_d.prev_end = k.continuous ? k.y : k.prev_end;
		r_d.overflow_shortage = MAX(MC_EPS, k.prev_end - limit);
		ci++;
	} else {
		r_d.overflowed = true; // nothing to cut at: the last column holds it all
		r_d.overflow_shortage = MAX(MC_EPS, p_end - limit);
	}
	r_ci = ci;
}

// p_rows: the height of each row of p_count columns when the rows differ (a nested container laid out in plan rows), the last one
// repeating; p_height then is not used.
//
// p_bands: the side by side items of flex and grid lines that are cut each on its own (McBand). The columns that reach a band cut each of
// its items at the item's own best break (the forced breaks inside an item, its orphans and widows are its own), and the column ends at the
// earliest of those cuts; the next column holds what each item has left, each from where it was cut (McBandRun records where). The band ends
// at the tallest of what the items have left, which can be less than the flow it took: what follows is shrunk up by the difference
// (McShrink), from the band's bottom on.
void mc_fill(const LocalVector<McCandidate> &p_cands, float p_y0, float p_end, float p_height, McFill &r_out, float p_top0 = 0.0f, const LocalVector<float> *p_rows = nullptr, int p_count = 1, const LocalVector<McBand> *p_bands = nullptr) {
	r_out.starts.clear();
	r_out.ends.clear();
	r_out.tops.clear();
	r_out.bots.clear();
	r_out.band_runs.clear();
	r_out.shrinks.clear();
	r_out.last_shr = 0.0f;
	r_out.tops.push_back(p_top0);
	float cur_top = p_top0;
	r_out.shortage = INFINITY;
	r_out.overflowed = false;
	r_out.imperfect = false;
	r_out.starts.push_back(p_y0);
	float s = p_y0;
	uint32_t ci = 0;
	// The band the columns are cutting now: where each item starts in this column (INFINITY: it has ended) and which candidate it is at.
	int ab = -1;
	uint32_t ab_marker = 0;
	LocalVector<float> istart;
	LocalVector<uint32_t> ici;
	LocalVector<float> tmp_istart;
	LocalVector<uint32_t> tmp_ici;
	struct BandOut {
		bool any_cut = false;
		bool forced = false;
		float next_start = INFINITY;
		float extent = 0.0f; // how tall the column's content is, from where it starts
		int kind = MC_PERFECT;
		bool imperfect = false;
		bool overflowed = false;
		float shortage = INFINITY;
		float rem_max = 0.0f; // the most any item has left (when none is cut)
	};
	BandOut tmp_out;
	int tmp_band = -1;
	float shr = 0.0f; // what the bands that ended in this column have given back: what comes after them is that much higher
	auto band_advance = [&](const McBand &p_b, bool p_entering, float p_s, float p_limit, BandOut &r_o) {
		r_o = BandOut();
		const uint32_t n = p_b.items.size();
		tmp_istart.resize(n);
		tmp_ici.resize(n);
		McNoBandHook none;
		for (uint32_t i = 0; i < n; i++) {
			tmp_istart[i] = INFINITY;
			tmp_ici[i] = p_entering ? 0 : ici[i];
			if (!p_entering && istart[i] == INFINITY) {
				continue;
			}
			const McBandItem &it = p_b.items[i];
			const float si = p_entering ? p_s : istart[i];
			const float li = p_entering ? p_limit : si + (p_limit - p_s);
			bool cut = false;
			bool forced = false;
			int kind = MC_PERFECT;
			float ns = 0.0f;
			float pe = 0.0f;
			if (p_entering && it.top >= li - MC_EPS) {
				// The item starts below this column: it moves whole to the next.
				cut = true;
				ns = it.top;
				pe = it.top;
			} else {
				McDecision d;
				uint32_t c = tmp_ici[i];
				mc_decide(it.cands, c, si, li, it.end, d, none, nullptr);
				tmp_ici[i] = c;
				if (d.overflowed) {
					r_o.overflowed = true;
					r_o.shortage = MIN(r_o.shortage, d.overflow_shortage);
				}
				if (d.cut) {
					cut = true;
					ns = d.next_start;
					pe = d.prev_end;
					forced = d.forced;
					kind = d.kind;
					if (d.imperfect) {
						r_o.imperfect = true;
					}
					if (!d.forced) {
						float sh = d.nonfit;
						if (it.end > li) {
							sh = MIN(sh, it.end - li);
						}
						if (sh > MC_EPS) {
							r_o.shortage = MIN(r_o.shortage, sh);
						}
					}
				}
			}
			if (cut) {
				if (ns <= si + MC_EPS) {
					ns = si + MC_EPS * 2.0f;
				}
				tmp_istart[i] = ns;
				r_o.any_cut = true;
				r_o.forced = r_o.forced || forced;
				r_o.kind = MIN(r_o.kind, kind);
				r_o.next_start = MIN(r_o.next_start, ns);
				r_o.extent = MAX(r_o.extent, pe - si);
			} else {
				r_o.extent = MAX(r_o.extent, it.end - si);
				r_o.rem_max = MAX(r_o.rem_max, it.end - si);
			}
		}
	};
	// What a column that reaches a band that has not been cut yet makes of it: the evaluation is kept until the cut it gives is chosen.
	auto band_hook = [&](int p_band, float p_s, float p_limit) {
		McBandEval e;
		band_advance((*p_bands)[p_band], true, p_s, p_limit, tmp_out);
		tmp_band = p_band;
		if (tmp_out.any_cut) {
			e.cut = true;
			e.forced = tmp_out.forced;
			e.kind = tmp_out.kind;
			e.next_start = tmp_out.next_start;
			e.prev_end = p_s + tmp_out.extent - shr;
		} else {
			// No item can be cut here (the ones that overflow the column have nowhere to be cut): the band is passed.
			r_out.shortage = MIN(r_out.shortage, tmp_out.shortage);
		}
		return e;
	};
	auto push_column = [&](float p_end_at, float p_next, float p_bot, float p_top) {
		r_out.ends.push_back(p_end_at);
		r_out.starts.push_back(p_next);
		r_out.bots.push_back(p_bot);
		cur_top = p_top;
		r_out.tops.push_back(cur_top);
		s = p_next;
	};
	for (int guard = 0; guard < 200000; guard++) {
		float height_here = p_height;
		if (p_rows && !p_rows->is_empty()) {
			const int row = (int)(r_out.starts.size() - 1) / MAX(1, p_count);
			height_here = (*p_rows)[MIN((uint32_t)row, p_rows->size() - 1)];
		}
		const float limit_base = height_here == INFINITY ? INFINITY : s + height_here - cur_top;
		shr = 0.0f;
		if (ab >= 0) {
			// The band carries on in this column: each item from where it was cut.
			const McBand &bd = (*p_bands)[ab];
			McBandRun &run = r_out.band_runs[r_out.band_runs.size() - 1];
			for (uint32_t i = 0; i < istart.size(); i++) {
				run.starts[i].push_back(istart[i]);
			}
			BandOut o;
			band_advance(bd, false, s, limit_base, o);
			if (o.overflowed) {
				r_out.overflowed = true;
			}
			r_out.shortage = MIN(r_out.shortage, o.shortage);
			if (o.imperfect) {
				r_out.imperfect = true;
			}
			if (o.any_cut) {
				istart = tmp_istart;
				ici = tmp_ici;
				push_column(s + o.extent, o.next_start, p_cands[ab_marker].res_bottom, p_cands[ab_marker].res_top);
				if (UpdateBudget::exceeded()) {
					break;
				}
				continue;
			}
			// The band ends in this column, at the tallest of what the items have left. What follows comes up to there.
			const int ab_band = ab;
			ab = -1;
			shr = MAX(0.0f, bd.bottom - (s + o.rem_max));
			if (shr > MC_EPS) {
				McShrink sk;
				sk.at = bd.bottom;
				sk.amount = shr;
				sk.band = ab_band;
				r_out.shrinks.push_back(sk);
			} else {
				shr = 0.0f;
			}
			ci = ab_marker + 1;
		}
		const float limit = limit_base + shr;
		tmp_band = -1;
		McDecision d;
		mc_decide(p_cands, ci, s, limit, p_end, d, band_hook, p_bands);
		if (!d.cut) {
			if (d.overflowed) {
				r_out.overflowed = true;
				r_out.shortage = MIN(r_out.shortage, d.overflow_shortage);
			}
			r_out.last_shr = shr;
			break;
		}
		if (d.overflowed) {
			r_out.overflowed = true;
			r_out.shortage = MIN(r_out.shortage, d.overflow_shortage);
		}
		if (d.imperfect) {
			r_out.imperfect = true;
		}
		if (!d.forced) {
			float sh = d.nonfit;
			if (p_end > limit) {
				sh = MIN(sh, p_end - limit);
			}
			if (sh > MC_EPS) {
				r_out.shortage = MIN(r_out.shortage, sh);
			}
		}
		float next_start = d.next_start;
		if (next_start <= s + MC_EPS) {
			next_start = s + MC_EPS * 2.0f;
		}
		float bot = 0.0f;
		float top = 0.0f;
		if (d.band) {
			// The column ends inside a band: from here each item goes on from its own cut.
			const McCandidate &mk = p_cands[d.band_marker];
			McBandRun run;
			run.band = mk.band;
			run.first_col = (int)r_out.starts.size() - 1;
			run.starts.resize(tmp_istart.size());
			for (uint32_t i = 0; i < run.starts.size(); i++) {
				run.starts[i].push_back(s);
			}
			r_out.band_runs.push_back(run);
			ab = mk.band;
			ab_marker = d.band_marker;
			istart = tmp_istart;
			ici = tmp_ici;
			if (tmp_out.overflowed) {
				r_out.overflowed = true;
			}
			r_out.shortage = MIN(r_out.shortage, tmp_out.shortage);
			if (tmp_out.imperfect) {
				r_out.imperfect = true;
			}
		} else if (d.chosen >= 0) {
			bot = p_cands[d.chosen].res_bottom;
			top = p_cands[d.chosen].res_top;
		}
		if (d.band) {
			bot = p_cands[d.band_marker].res_bottom;
			top = p_cands[d.band_marker].res_top;
		}
		push_column(d.band ? d.prev_end : d.prev_end - shr, next_start, bot, top);
		if (UpdateBudget::exceeded()) {
			break;
		}
	}
}

// The column height that balances the content of p_y0..p_end over p_count columns, within p_limit.
float mc_balance(const LocalVector<McCandidate> &p_cands, float p_y0, float p_end, float p_trailing_margin, int p_count, float p_limit, McFill &r_out, float p_top0 = 0.0f, const LocalVector<McBand> *p_bands = nullptr) {
	// Chrome's first guess counts the margin after the last block too (it takes no room in a column).
	float h = ceil_lu(MAX(0.0f, p_end + p_trailing_margin - p_y0 + p_top0) / (float)p_count);
	if (h > p_limit) {
		h = p_limit;
	}
	for (int iter = 0; iter < 400; iter++) {
		mc_fill(p_cands, p_y0, p_end, h, r_out, p_top0, nullptr, 1, p_bands);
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
	Vector<int> srcs; // the cuts between lines (indexes of the band's candidates) it is made of: each is held to its orphans and widows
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
			for (int q = 0; q < c.srcs.size(); q++) {
				a.srcs.push_back(c.srcs[q]);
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
			r.srcs = a.srcs;
			for (int q = 0; q < b.srcs.size(); q++) {
				r.srcs.push_back(b.srcs[q]);
			}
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
	// A container nested in another one's columns (McPlan): the rows of columns have the heights of the outer columns it spans, one
	// row under the other without a gap. Set before arrange(); row_top_v and row_h_v are what arrange() makes of it.
	const LocalVector<float> *plan_rows = nullptr;
	LocalVector<float> row_top_v; // per row, from set_top
	LocalVector<float> row_h_v; // per row but the last
	// The nested multicol containers collect() met in the flow it is cutting (outside bands), for the outer container to plan.
	LocalVector<BoxId> nested_seen;
	int band_depth = 0;
	// collect() leaves the end of the content of the box it was asked about in last_end; nostretch is an item of a flex or grid line whose
	// cuts are wanted without the space it is stretched into.
	float last_end = 0.0f;
	BoxId nostretch = INVALID_BOX;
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
			return Vector2(dx(p_k % wrap_n), set_top + row_top(p_k / wrap_n) - (*starts)[p_k] + top);
		}
		return Vector2(dx(p_k), set_top - (*starts)[p_k] + top);
	}
	float row_top(int p_row) const { return row_top_v.is_empty() ? (float)p_row * row_pitch : row_top_v[MIN((uint32_t)p_row, row_top_v.size() - 1)]; }
	// The height of the columns of row p_row (a column's own height, not the row's under it).
	float row_height(int p_row, bool p_last) const {
		if (p_last) {
			return last_row_h;
		}
		return row_h_v.is_empty() ? col_h_full : row_h_v[MIN((uint32_t)p_row, row_h_v.size() - 1)];
	}
	// How tall column p_k is.
	float col_height(int p_k) const {
		if (wrap_n > 0) {
			return row_height(p_k / wrap_n, p_k >= last_row_first);
		}
		return set_height;
	}
	// The edges the cloned ancestors of p_box (up to the multicol container) repeat at the top of column p_k (p_top) and at the bottom
	// of column p_k (p_bottom, when they carry on into the next column).
	void clone_ancestor_edges(BoxId p_box, int p_k, float &r_top, float &r_bottom) const {
		r_top = 0.0f;
		r_bottom = 0.0f;
		// The columns themselves, not those of an item of a band that is cut on its own: the edges are repeated where the columns are cut.
		const LocalVector<float> &st = edge_starts ? *edge_starts : *starts;
		const float col_start = st[p_k];
		const float next_start = (uint32_t)(p_k + 1) < st.size() ? st[p_k + 1] : INFINITY;
		for (BoxId a = ctx.b(p_box).parent; a != INVALID_BOX && a != box; a = ctx.b(a).parent) {
			const Box &ab = ctx.b(a);
			if (!ab.style || ab.style->effects().box_decoration_break != 1) {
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
	// Where the top of column p_k is (what sits under the block-start edges that cloned blocks repeat there starts below tops[k]).
	float column_top(int p_k) const {
		if (wrap_n > 0) {
			return set_top + row_top(p_k / wrap_n);
		}
		return set_top;
	}
	// Where column p_k ends, for the pieces of a box that is cut at its end.
	float column_bottom(int p_k) const {
		if (wrap_n > 0) {
			return set_top + row_top(p_k / wrap_n) + row_height(p_k / wrap_n, p_k >= last_row_first);
		}
		return set_top + set_height;
	}

	// The side by side items that are cut each on its own (McBand), found by collect_bands(): the candidates hold a marker for each.
	LocalVector<McBand> bands;
	// What each item of a band has been cut at, from the columns that p_fill and p_tail hold after their first p_t: p_tail balanced the
	// columns from p_t on.
	static void merge_tail(McFill &r_fill, const McFill &p_tail, int p_t) {
		LocalVector<McBandRun> runs;
		for (uint32_t i = 0; i < r_fill.band_runs.size(); i++) {
			if (r_fill.band_runs[i].first_col + (int)r_fill.band_runs[i].starts[0].size() <= p_t) {
				runs.push_back(r_fill.band_runs[i]);
			}
		}
		for (uint32_t i = 0; i < p_tail.band_runs.size(); i++) {
			McBandRun r = p_tail.band_runs[i];
			r.first_col += p_t;
			runs.push_back(r);
		}
		r_fill.band_runs = runs;
		const float tail_from = p_tail.starts.is_empty() ? INFINITY : p_tail.starts[0];
		LocalVector<McShrink> sh;
		for (uint32_t i = 0; i < r_fill.shrinks.size(); i++) {
			if (r_fill.shrinks[i].at <= tail_from + MC_EPS) {
				sh.push_back(r_fill.shrinks[i]);
			}
		}
		for (uint32_t i = 0; i < p_tail.shrinks.size(); i++) {
			sh.push_back(p_tail.shrinks[i]);
		}
		r_fill.shrinks = sh;
		r_fill.last_shr = p_tail.last_shr;
	}

	// Decides the columns of one set of content (p_cands, from p_y0 to p_end) and how tall the set is: fills the columns, balances
	// them, and with a column-height cuts them into rows. Fills r_fill, points `starts` at it, and returns the set's height.
	float arrange(const ComputedStyle &p_style, const LocalVector<McCandidate> &p_cands, float p_y0, float p_end, float p_trailing, float p_avail, bool p_final, McFill &r_fill) {
		const bool balance = p_style.grid().column_fill == 0;
		wrap_n = 0;
		row_pitch = 0.0f;
		last_row_first = 0;
		float height = -1.0f;
		if (p_style.grid().column_height.kind == Length::FIXED) {
			height = MAX(0.0f, p_style.grid().column_height.px);
			if (p_avail != INFINITY) {
				height = MIN(height, p_avail);
			}
		}
		const bool wrap = p_style.grid().column_wrap == 2 || (p_style.grid().column_wrap == 0 && height >= 0.0f);
		if (height < 0.0f && p_style.grid().column_wrap == 2 && p_avail != INFINITY) {
			height = p_avail;
		}
		starts = &r_fill.starts;
		tops = &r_fill.tops;
		set_top = p_y0;
		row_top_v.clear();
		row_h_v.clear();
		if (plan_rows && !plan_rows->is_empty() && height < 0.0f) {
			return arrange_in_rows(p_style, p_cands, p_y0, p_end, p_trailing, r_fill);
		}
		if (height < 0.0f) {
			float hcol = 0.0f;
			if (balance) {
				hcol = mc_balance(p_cands, p_y0, p_end, p_trailing, count, p_avail, r_fill, 0.0f, &bands);
			} else {
				hcol = p_avail;
				mc_fill(p_cands, p_y0, p_end, hcol, r_fill, 0.0f, nullptr, 1, &bands);
			}
			if (hcol == INFINITY) {
				hcol = 0.0f;
				for (uint32_t k = 0; k < r_fill.starts.size(); k++) {
					const float e = k < r_fill.ends.size() ? r_fill.ends[k] : p_end - r_fill.last_shr;
					hcol = MAX(hcol, e - r_fill.starts[k]);
				}
			}
			set_height = hcol;
			col_h_full = last_row_h = hcol;
			return hcol;
		}
		mc_fill(p_cands, p_y0, p_end, height, r_fill, 0.0f, nullptr, 1, &bands);
		const int m = (int)r_fill.starts.size();
		const int full_rows = wrap ? (m - 1) / MAX(1, count) : 0;
		float last_h = height;
		if (balance && (wrap || m <= count)) {
			// Only the last row's columns are balanced.
			const int t = wrap ? full_rows * count : 0;
			McFill tail;
			last_h = mc_balance(p_cands, r_fill.starts[t], p_end, p_trailing, count, height, tail, r_fill.tops[t], &bands);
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
			merge_tail(r_fill, tail, t);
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
	// A nested container's columns: the rows have the heights the outer container gave (plan_rows), all but the last full, the last
	// balanced within its height (Chrome: a fragmented multicol container fills the fragmentainer it is in, and balances what is left
	// in the last). Returns the height of all the rows.
	float arrange_in_rows(const ComputedStyle &p_style, const LocalVector<McCandidate> &p_cands, float p_y0, float p_end, float p_trailing, McFill &r_fill) {
		const bool balance = p_style.grid().column_fill == 0;
		const LocalVector<float> &rows = *plan_rows;
		mc_fill(p_cands, p_y0, p_end, 0.0f, r_fill, 0.0f, &rows, count, &bands);
		const int m = (int)r_fill.starts.size();
		const int rows_used = (m - 1) / MAX(1, count) + 1;
		const int t = (rows_used - 1) * count;
		const float limit = rows[MIN((uint32_t)(rows_used - 1), rows.size() - 1)];
		float last_h = limit;
		if (balance) {
			McFill tail;
			last_h = mc_balance(p_cands, r_fill.starts[t], p_end, p_trailing, count, limit, tail, r_fill.tops[t], &bands);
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
			merge_tail(r_fill, tail, t);
		} else {
			// column-fill: auto: the row is as tall as its tallest column's content.
			last_h = 0.0f;
			for (int k = t; k < m; k++) {
				const float e = (uint32_t)k < r_fill.ends.size() ? r_fill.ends[k] : p_end - r_fill.last_shr;
				last_h = MAX(last_h, e - r_fill.starts[k] + r_fill.tops[k]);
			}
			last_h = MIN(last_h, limit);
		}
		float top = 0.0f;
		for (int r = 0; r < rows_used; r++) {
			row_top_v.push_back(top);
			if (r < rows_used - 1) {
				const float h = rows[MIN((uint32_t)r, rows.size() - 1)];
				row_h_v.push_back(h);
				top += h;
			}
		}
		wrap_n = count;
		row_pitch = 0.0f;
		last_row_first = t;
		last_row_h = last_h;
		col_h_full = rows[0];
		set_height = last_h;
		return top + last_h;
	}
	float s_row_gap = 0.0f;
	template <class T>
	void save_rows(T &r_set) const {
		r_set.row_top_v = row_top_v;
		r_set.row_h_v = row_h_v;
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

	// A multicol container in the flow that the outer container's columns may cut across (Chrome fragments a nested multicol
	// container: its columns fill what is left of the outer column and the rest carries on in a new row of columns in the next one).
	// Only one with an auto height and one set of columns is: the rest stay whole.
	bool nested_fragmentable(BoxId p_id) {
		const Box &bx = ctx.b(p_id);
		if (bx.type != BOX_BLOCK_CONTAINER || bx.inline_level || !bx.style) {
			return false;
		}
		const ComputedStyle &s = *bx.style;
		if (!s.is_multicol() || s.float_side != 0 || s.is_scroll_container() || (ctx.eng.size_axes(p_id) & CONTAINER_AXIS_BLOCK) || is_avoid(s.grid().break_inside)) {
			return false;
		}
		if (s.height.kind != Length::AUTO || s.grid().column_height.kind == Length::FIXED || (s.min_height.kind == Length::FIXED && s.min_height.px > 0.0f) || s.max_height.kind == Length::FIXED) {
			return false;
		}
		const McNested *info = ctx.tree.mc_nested.getptr(p_id);
		return info && info->single_set;
	}
	// Whether p_id is laid out in rows of columns that the outer container's columns hold one each of.
	bool nested_split(BoxId p_id) { return ctx.mc_plan_key(p_id) != 0 && ctx.tree.mc_nested.has(p_id); }

	// The cuts of a nested container: anywhere in its columns where the first column has room for something, or, when it is already
	// laid out in rows, at the ends of its rows.
	void collect_nested(BoxId p_id, bool p_avoid, LocalVector<McCandidate> &r_out) {
		const McNested &info = *ctx.tree.mc_nested.getptr(p_id);
		const Box &bx = ctx.b(p_id);
		const float top = bx.border_rect.position.y + bx.border.top + bx.padding.top;
		const float bottom = bx.border_rect.position.y + bx.border_rect.size.y - bx.border.bottom - bx.padding.bottom;
		if (band_depth == 0) {
			nested_seen.push_back(p_id);
		}
		if (band_depth == 0 && ctx.mc_plan_key(p_id) != 0 && info.rows.size() > 1) {
			float y = top;
			for (uint32_t r = 0; r + 1 < info.rows.size(); r++) {
				y += info.rows[r];
				McCandidate k;
				k.y = y;
				k.start = y;
				k.prev_end = y;
				k.forced = true;
				r_out.push_back(k);
			}
		} else if (band_depth == 0 && bottom - top > info.first_min + MC_EPS) {
			McCandidate k;
			k.continuous = true;
			k.prev_end = top + info.first_min;
			k.y = bottom;
			k.start = bottom;
			k.kind = p_avoid ? MC_AVOID : MC_PERFECT;
			r_out.push_back(k);
		}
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
				return bx.style->border_collapse ? 0.0f : bx.style->border_spacing_v;
			}
			if (bx.border.bottom + bx.padding.bottom > 0.0f || bx.type != BOX_BLOCK_CONTAINER) {
				return 0.0f;
			}
			p_id = last_in_flow(p_id);
		}
		return 0.0f;
	}

	// Takes the spacing under the last row of a separated-borders table that ends the flow of p_id out of the boxes it ends: Chrome gives
	// the table (and the blocks around it that end with it) a height without it in columns. A box cut over columns has its pieces
	// trimmed by place() instead.
	void trim_trailing(BoxId p_id, float p_amount) {
		for (int depth = 0; depth < 64 && p_id != INVALID_BOX && p_amount > 0.0f; depth++) {
			Box &bx = ctx.b(p_id);
			if (!bx.style || monolithic(p_id) || bx.has_inline_children) {
				return;
			}
			if (bx.block_fragments.is_empty()) {
				const float cut = MIN(p_amount, bx.border_rect.size.y);
				bx.border_rect.size.y -= cut;
				if (journal && cut > 0.0f) {
					McUndo u;
					u.kind = McUndo::RESIZE;
					u.box = p_id;
					u.d = Vector2(0.0f, cut);
					journal->push_back(u);
				}
			}
			if (bx.style->display == DISPLAY_TABLE || bx.type != BOX_BLOCK_CONTAINER) {
				return;
			}
			p_id = last_in_flow(p_id);
		}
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
			const uint8_t v = p_before ? bx.style->grid().break_before : bx.style->grid().break_after;
			r = MAX(r, is_forced(v) ? 2 : (is_avoid(v) ? 1 : 0));
			if (monolithic(p_id) || bx.has_inline_children) {
				break;
			}
			if (multi_item(p_id) && first_in_flow(p_id) != last_in_flow(p_id)) {
				break; // side by side items: a break inside one of them is not one before or after the container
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
	bool rows_seen = false; // the last mark_cut_rows() met a table row in the run: with none, the marks are the same wherever the columns cut
	bool mark_cut_rows(BoxId p_first, BoxId p_last, const LocalVector<float> &p_starts) {
		bool changed = false;
		rows_seen = false;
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
			layout_work().mc_mark_visits++;
			const Box &bx = ctx.b(id);
			if (bx.style && bx.style->display == DISPLAY_TABLE_ROW) {
				rows_seen = true;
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
						const BoxId run_parent = ctx.b(p_last).parent;
						for (BoxId u = c; u != INVALID_BOX && u != run_parent; u = ctx.b(u).parent) {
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
			band_depth++;
			if (last - first == 1 && bb > bt) {
				collect(items[first].id, p_avoid, r_out);
			} else if (band_depth == 1 && (ctx.b(p_id).type == BOX_FLEX || ctx.b(p_id).type == BOX_GRID)) {
				// Side by side items of a flex or grid line: each is cut on its own (McBand), and the flow holds a marker for the band.
				McBand band;
				band.container = p_id;
				band.top = bt;
				// The space an item is stretched into is not fragmentable, as the line it is in is as tall as its tallest item here (Chrome sizes
				// the line of each fragment from what its items hold); but a line that is taller than every item (a definite track, a
				// container with a height) has a size of its own, which the items fill and the columns cut through.
				for (int pass = 0; pass < 2; pass++) {
					band.items.clear();
					band.bottom = -INFINITY;
					band.forced = false;
					for (uint32_t i = first; i < last; i++) {
						McBandItem it;
						it.id = items[i].id;
						it.top = items[i].top;
						it.nat_bottom = items[i].bottom;
						nostretch = pass == 0 ? items[i].id : INVALID_BOX;
						last_end = items[i].bottom;
						collect(items[i].id, p_avoid, it.cands);
						nostretch = INVALID_BOX;
						it.end = pass == 1 ? items[i].bottom : MAX(items[i].top, MIN(items[i].bottom, last_end));
						band.bottom = MAX(band.bottom, it.end);
						for (uint32_t q = 0; q < it.cands.size(); q++) {
							band.forced = band.forced || it.cands[q].forced;
						}
						band.items.push_back(it);
					}
					if (pass == 0 && bb - band.bottom <= MC_EPS) {
						break;
					}
				}
				McCandidate mk;
				mk.y = bt;
				mk.start = bt;
				mk.prev_end = bt;
				mk.band = (int)bands.size();
				bands.push_back(band);
				r_out.push_back(mk);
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
						if (own[c].continuous) {
							v.lo = own[c].prev_end;
							v.hi = own[c].y;
							v.pe = own[c].prev_end;
						} else {
							v.lo = v.hi = own[c].y;
							v.pe = own[c].prev_end;
							if (own[c].lines) {
								v.srcs.push_back((int)all.size());
							}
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
						for (int q = 0; q < v.srcs.size(); q++) {
							const McCandidate &src = all[v.srcs[q]];
							if (q == 0) {
								k.lines = src.lines;
								k.line_idx = src.line_idx;
								k.orphans = src.orphans;
								k.widows = src.widows;
							} else {
								McLineRef ref;
								ref.lines = src.lines;
								ref.line_idx = src.line_idx;
								ref.orphans = src.orphans;
								ref.widows = src.widows;
								k.more_lines.push_back(ref);
							}
						}
					}
					r_out.push_back(k);
				}
			}
			band_depth--;
			prev_band_bottom = bb;
			prev_first = first;
			prev_last = last;
			first = last;
		}
		return true;
	}

	// The cuts inside the block p_id. p_root: the multicol container itself, which is not atomic to its own content.
	void collect(BoxId p_id, bool p_avoid, LocalVector<McCandidate> &r_out, bool p_root = false) {
		if (UpdateBudget::exceeded()) {
			return;
		}
		if (!p_root && monolithic(p_id)) {
			if (nested_fragmentable(p_id)) {
				collect_nested(p_id, p_avoid, r_out);
			}
			return;
		}
		Box &bx = ctx.b(p_id);
		const ComputedStyle &s = *bx.style;
		const bool avoid = p_avoid || (!p_root && is_avoid(s.grid().break_inside));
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
				c.orphans = s.inherited_text().orphans;
				c.widows = s.inherited_text().widows;
				r_out.push_back(c);
			}
			if (n > 0) {
				lo = bx.lines[n - 1].rect.position.y + bx.lines[n - 1].rect.size.y;
				have_lo = true;
			}
		} else if (multi_item(p_id) && collect_bands(p_id, avoid, r_out, lo)) {
			have_lo = true;
		} else {
			collect_sequence(bx.first_child, INVALID_BOX, avoid, r_out);
			const BoxId last = last_in_flow(p_id);
			if (last != INVALID_BOX) {
				lo = ctx.b(last).border_rect.position.y + ctx.b(last).border_rect.size.y;
				have_lo = true;
			}
		}
		if (!p_root && have_lo && !bx.frag_top && bx.parent != INVALID_BOX && ctx.b(bx.parent).style && ctx.b(bx.parent).style->display == DISPLAY_TABLE_ROW && s.vertical_align.kind != VerticalAlign::TOP) {
			// A cell of a row the cut passes through is laid out aligned to the top (mark_cut_rows()), so the cuts in it are where its content
			// would be then, not where a bottom, middle or baseline alignment has put it now.
			const BoxId fc = bx.has_inline_children ? INVALID_BOX : first_in_flow(p_id);
			float content_top = NAN;
			if (bx.has_inline_children && bx.lines.size() > 0) {
				content_top = bx.lines[0].rect.position.y;
			} else if (fc != INVALID_BOX) {
				content_top = ctx.b(fc).border_rect.position.y - ctx.b(fc).margin.top;
			}
			if (!Math::is_nan(content_top)) {
				const float shift = content_top - (bx.border_rect.position.y + bx.border.top + bx.padding.top);
				if (shift > MC_EPS) {
					for (uint32_t i = first_cand; i < r_out.size(); i++) {
						r_out[i].y -= shift;
						r_out[i].start -= shift;
						r_out[i].prev_end -= shift;
					}
					lo -= shift;
				}
			}
		}
		// Free space inside the box (a height or min-height it does not fill, or no content at all) may be cut anywhere.
		bool sized = !p_root && (s.height.kind == Length::FIXED || (s.min_height.kind == Length::FIXED && s.min_height.px > 0.0f));
		const bool explicit_sized = sized;
		if (!p_root && !sized && have_lo && bx.parent != INVALID_BOX && p_id != nostretch) {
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
		if (!p_root) {
			// Where the content of this box ends, not counting the space it is stretched into (collect_bands() asks for it).
			const float box_bottom = bx.border_rect.position.y + bx.border_rect.size.y;
			if (explicit_sized || !have_lo) {
				last_end = box_bottom;
			} else {
				const BoxId lc = bx.has_inline_children ? INVALID_BOX : last_in_flow(p_id);
				last_end = MIN(box_bottom, lo + (lc != INVALID_BOX ? MAX(0.0f, ctx.b(lc).margin.bottom) : 0.0f) + bx.border.bottom + bx.padding.bottom);
			}
		}
		const bool in_row_or_band = !p_root && bx.parent != INVALID_BOX && ctx.b(bx.parent).style && (ctx.b(bx.parent).type == BOX_FLEX || ctx.b(bx.parent).type == BOX_GRID || ctx.b(bx.parent).style->display == DISPLAY_TABLE_ROW);
		if (!p_root && have_lo && !in_row_or_band && bx.type == BOX_BLOCK_CONTAINER && s.display != DISPLAY_TABLE_CELL && s.effects().box_decoration_break != 1 && bx.border.bottom + bx.padding.bottom > MC_EPS) {
			// The block-end border and padding go in the next column when the content ends flush with this one (Chrome gives them a fragment
			// of their own there), rather than a line or a child being moved to make room for them.
			const BoxId lc = bx.has_inline_children ? INVALID_BOX : last_in_flow(p_id);
			McCandidate k;
			k.prev_end = lo;
			k.y = lo + (lc != INVALID_BOX ? MAX(0.0f, ctx.b(lc).margin.bottom) : 0.0f);
			k.start = k.y;
			k.kind = MC_LAST_RESORT;
			k.trail = true;
			r_out.push_back(k);
		}
		if (!p_root && s.effects().box_decoration_break == 1) {
			// A cut inside a block that clones its edges repeats them: the block-end edges under the content that stays in the column
			// and the block-start edges above what goes on in the next.
			const float top_edge = bx.border.top + bx.padding.top;
			const float bottom_edge = bx.border.bottom + bx.padding.bottom;
			for (uint32_t i = first_cand; i < r_out.size(); i++) {
				r_out[i].res_top += top_edge;
				r_out[i].res_bottom += bottom_edge;
				if (r_out[i].band >= 0) {
					// The cuts inside the items of a band repeat the edges too.
					McBand &bd = bands[r_out[i].band];
					for (uint32_t q = 0; q < bd.items.size(); q++) {
						for (uint32_t w = 0; w < bd.items[q].cands.size(); w++) {
							bd.items[q].cands[w].res_top += top_edge;
							bd.items[q].cands[w].res_bottom += bottom_edge;
						}
					}
				}
			}
		}
	}

	// ---- Spanners that are not children of the container ----
	//
	// A `column-span: all` box may be a deeper descendant, through boxes that are plain blocks: Chrome splits each of those around it, into a
	// part before and a part after, the parts laid out in the column sets above and below the spanner (the first part has no block-end
	// edges, the next no block-start edges). Here the container lays a run of its children out, a spanner, the next run, and so on, as it
	// does for a child spanner; the boxes in between are shown to the layout cut in two (split_apply(): only the children before or after the
	// spanner are linked, and Box::mc_cut keeps the edges the other part has out), and their pieces are put together afterwards
	// (split_merge()).

	bool is_spanner(BoxId p_id) {
		const Box &bx = ctx.b(p_id);
		return bx.style && bx.style->grid().column_span == 1 && !bx.inline_level && !ctx.is_out_of_flow(p_id) && !ctx.is_float(p_id) && !ctx.is_outside_marker(p_id) && bx.type != BOX_TEXT;
	}

	// A box a spanner inside it splits: a plain block that holds blocks (no inline content of its own, no new formatting context, no
	// columns of its own).
	bool splittable(BoxId p_id) {
		const Box &bx = ctx.b(p_id);
		if (bx.type != BOX_BLOCK_CONTAINER || bx.inline_level || bx.has_inline_children || !bx.style || monolithic(p_id) || bx.establishes_bfc || bx.orthogonal || bx.frame_root) {
			return false;
		}
		const Display d = bx.style->display;
		return (d == DISPLAY_BLOCK || d == DISPLAY_LIST_ITEM) && !bx.style->is_scroll_container() && bx.style->overflow_y == OVERFLOW_VISIBLE && !ctx.is_out_of_flow(p_id) && !ctx.is_float(p_id);
	}

	// The first spanner in p_top (not p_top itself) that comes after p_after in tree order (any, for INVALID_BOX), reached through boxes
	// that can be split.
	BoxId find_nested_spanner(BoxId p_top, BoxId p_after) {
		if (!splittable(p_top)) {
			return INVALID_BOX;
		}
		bool seen = p_after == INVALID_BOX;
		return find_nested_spanner_in(p_top, p_after, seen, 0);
	}
	BoxId find_nested_spanner_in(BoxId p_box, BoxId p_after, bool &r_seen, int p_depth) {
		if (p_depth > 32) {
			return INVALID_BOX;
		}
		for (BoxId c = ctx.b(p_box).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
			if (is_spanner(c)) {
				if (r_seen) {
					return c;
				}
				if (c == p_after) {
					r_seen = true;
				}
			} else if (splittable(c)) {
				const BoxId r = find_nested_spanner_in(c, p_after, r_seen, p_depth + 1);
				if (r != INVALID_BOX) {
					return r;
				}
			}
		}
		return INVALID_BOX;
	}

	struct SplitSaved {
		BoxId box = INVALID_BOX;
		BoxId first = INVALID_BOX;
		BoxId last = INVALID_BOX;
		BoxId hi = INVALID_BOX; // the child that now ends the list, and what followed it
		BoxId hi_next = INVALID_BOX;
		uint8_t cut = 0; // what Box::mc_cut was
		uint8_t now = 0; // what it is while the part is laid out
	};
	LocalVector<SplitSaved> split_saved;
	HashMap<BoxId, McSplitAcc> split_acc;

	// Shows the boxes from p_top down to the spanners p_in (the part after it is wanted) and p_out (the part before it is wanted) with
	// only the children that part has. Either may be INVALID_BOX.
	void split_apply(BoxId p_top, BoxId p_in, BoxId p_out) {
		LocalVector<BoxId> in_chain, out_chain; // the parent of the spanner first, p_top last
		for (int w = 0; w < 2; w++) {
			const BoxId sp = w == 0 ? p_in : p_out;
			LocalVector<BoxId> &chain = w == 0 ? in_chain : out_chain;
			if (sp == INVALID_BOX) {
				continue;
			}
			for (BoxId a = ctx.b(sp).parent; a != INVALID_BOX; a = ctx.b(a).parent) {
				chain.push_back(a);
				if (a == p_top) {
					break;
				}
			}
		}
		LocalVector<BoxId> boxes;
		for (BoxId a : in_chain) {
			boxes.push_back(a);
		}
		for (BoxId a : out_chain) {
			if (!boxes.has(a)) {
				boxes.push_back(a);
			}
		}
		struct Plan {
			BoxId box, lo, hi;
			uint8_t now;
		};
		LocalVector<Plan> plans;
		for (BoxId a : boxes) {
			const Box &ab = ctx.b(a);
			Plan pl;
			pl.box = a;
			pl.lo = ab.first_child;
			pl.hi = ab.last_child;
			pl.now = ab.mc_cut;
			for (uint32_t i = 0; i < in_chain.size(); i++) {
				if (in_chain[i] == a) {
					pl.lo = i == 0 ? ctx.b(p_in).next_sibling : in_chain[i - 1];
					pl.now |= 1;
				}
			}
			for (uint32_t i = 0; i < out_chain.size(); i++) {
				if (out_chain[i] == a) {
					if (i == 0) {
						BoxId prev = INVALID_BOX;
						for (BoxId c = ab.first_child; c != INVALID_BOX && c != p_out; c = ctx.b(c).next_sibling) {
							prev = c;
						}
						pl.hi = prev;
					} else {
						pl.hi = out_chain[i - 1];
					}
					pl.now |= 2;
				}
			}
			// The children from lo to hi; none when hi does not come after lo.
			bool ok = false;
			for (BoxId c = pl.lo; c != INVALID_BOX && pl.hi != INVALID_BOX; c = ctx.b(c).next_sibling) {
				if (c == pl.hi) {
					ok = true;
					break;
				}
			}
			if (!ok) {
				pl.lo = INVALID_BOX;
				pl.hi = INVALID_BOX;
			}
			plans.push_back(pl);
		}
		for (const Plan &pl : plans) {
			Box &ab = ctx.b(pl.box);
			SplitSaved sv;
			sv.box = pl.box;
			sv.first = ab.first_child;
			sv.last = ab.last_child;
			sv.cut = ab.mc_cut;
			sv.now = pl.now;
			if (pl.hi != INVALID_BOX) {
				sv.hi = pl.hi;
				sv.hi_next = ctx.b(pl.hi).next_sibling;
				ctx.b(pl.hi).next_sibling = INVALID_BOX;
			}
			ab.first_child = pl.lo;
			ab.last_child = pl.hi;
			ab.mc_cut = pl.now;
			ab.block_fragments.clear(); // what the part before left is in split_acc
			split_saved.push_back(sv);
		}
	}

	// Puts the children and marks back as split_apply() found them.
	void split_restore() {
		for (int i = (int)split_saved.size() - 1; i >= 0; i--) {
			const SplitSaved &sv = split_saved[i];
			Box &ab = ctx.b(sv.box);
			if (sv.hi != INVALID_BOX) {
				ctx.b(sv.hi).next_sibling = sv.hi_next;
			}
			ab.first_child = sv.first;
			ab.last_child = sv.last;
			ab.mc_cut = sv.cut;
		}
		split_saved.clear();
	}

	// The parts of each split box that were just placed are added to the ones before, and the box gets all of them as its pieces (the box
	// is the union). The last part gives the box back its block-start edges.
	void split_merge() {
		for (const SplitSaved &sv : split_saved) {
			Box &bx = ctx.b(sv.box);
			McSplitAcc &acc = split_acc[sv.box];
			Vector<InlineFragment> pieces = bx.block_fragments;
			if (pieces.is_empty()) {
				InlineFragment f;
				f.border_rect = bx.border_rect;
				pieces.push_back(f);
			}
			if (sv.now & 1) {
				pieces.write[0].first = false;
			}
			if (sv.now & 2) {
				pieces.write[pieces.size() - 1].last = false;
			}
			if (!(sv.now & 1)) {
				acc.top_margin = bx.margin.top;
				acc.top_padding = bx.padding.top;
				acc.top_border = bx.border.top;
				acc.have_top = true;
			}
			const Rect2 pre = bx.border_rect;
			for (int i = 0; i < pieces.size(); i++) {
				acc.frags.push_back(pieces[i]);
			}
			Rect2 uni;
			bool have = false;
			for (int pass = 0; pass < 2 && !have; pass++) {
				for (int i = 0; i < acc.frags.size(); i++) {
					const Rect2 &r = acc.frags[i].border_rect;
					if (pass == 0 && r.size.y <= 0.0f) {
						continue; // a part that holds nothing does not stretch the box
					}
					uni = have ? uni.merge(r) : r;
					have = true;
				}
			}
			bx.block_fragments = acc.frags;
			bx.border_rect = uni;
			bx.anchor = uni.position;
			if (journal) {
				McUndo un;
				un.kind = McUndo::FRAG;
				un.box = sv.box;
				un.r = Rect2(pre.position - uni.position, pre.size);
				journal->push_back(un);
			}
			if (!(sv.now & 2) && acc.have_top) {
				bx.margin.top = acc.top_margin;
				bx.padding.top = acc.top_padding;
				bx.border.top = acc.top_border;
				split_acc.erase(sv.box);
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
		// The last line whose top is not below p_y: the tops grow, so bisect.
		int lo = 0;
		int hi = (int)p_ifc.lines.size();
		while (lo < hi) {
			const int mid = (lo + hi) / 2;
			layout_work().mc_line_steps++;
			if (p_ifc.lines[mid].rect.position.y <= p_y + MC_EPS) {
				lo = mid + 1;
			} else {
				hi = mid;
			}
		}
		return MAX(lo - 1, 0);
	}

	// The content of an inline formatting context: each text fragment, inline fragment and atomic inline goes with its line.
	// `p_lines` holds each line's delta, from where the lines were before they moved.
	void move_inline_content(BoxId p_ifc, const LocalVector<float> &p_line_top, const LocalVector<Vector2> &p_deltas, BoxId p_parent, bool p_note = false) {
		auto delta_for = [&](float p_y) {
			if (p_deltas.is_empty()) {
				// No line boxes (only empty inline boxes, such as `<i></i>`): nothing to look up, so the column holding the
				// fragment's own position decides, as for a line at that position.
				return delta(col_of(p_y));
			}
			int lo = 0;
			int hi = (int)p_line_top.size();
			while (lo < hi) {
				const int mid = (lo + hi) / 2;
				layout_work().mc_line_steps++;
				if (p_line_top[mid] <= p_y + MC_EPS) {
					lo = mid + 1;
				} else {
					hi = mid;
				}
			}
			return p_deltas[MAX(lo - 1, 0)];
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

	// ---- Side by side items that are cut each on its own ----

	// Where an item of such a band goes: its own column starts, and whether it is stretched to the band (its last piece then ends where the
	// band's does).
	struct ItemPlace {
		LocalVector<float> starts;
		const LocalVector<float> *global = nullptr; // the starts of the columns themselves
		bool stretch = false;
		int last_col = 0; // the last column the band is cut over
		float band_end = 0.0f; // where the band ends there (natural y, after the shrinks)
	};
	HashMap<BoxId, ItemPlace> item_runs;
	const ItemPlace *band_item = nullptr; // for the box place() is placing now
	const LocalVector<float> *edge_starts = nullptr; // inside such an item: the starts of the columns

	// A band that its items cut apart ended in less flow than it took (McShrink): everything after it comes up by that much, and the boxes that
	// hold it are shorter. Then each item gets the starts of its own columns, in the geometry that results.
	void apply_bands(BoxId p_first, BoxId p_last, McFill &r_fill) {
		item_runs.clear();
		if (r_fill.band_runs.is_empty() && r_fill.shrinks.is_empty()) {
			return;
		}
		LocalVector<McShrink> sk;
		for (uint32_t i = 0; i < r_fill.shrinks.size(); i++) {
			sk.push_back(r_fill.shrinks[i]);
		}
		struct Desc {
			bool operator()(const McShrink &p_a, const McShrink &p_b) const { return p_a.at > p_b.at; }
		};
		sk.sort_custom<Desc>();
		auto shift_after = [&](BoxId p_c, const McShrink &p_k, BoxId p_skip) {
			if (p_c != p_skip && ctx.b(p_c).border_rect.position.y >= p_k.at - MC_EPS) {
				const Vector2 d(0.0f, -p_k.amount);
				ctx.shift_subtree(p_c, d, false);
				note_shift(p_c, d);
			}
		};
		for (uint32_t q = 0; q < sk.size(); q++) {
			const McShrink &k = sk[q];
			BoxId x = bands[k.band].container;
			for (BoxId c = ctx.b(x).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
				shift_after(c, k, INVALID_BOX);
			}
			while (x != INVALID_BOX && x != box) {
				Box &xb = ctx.b(x);
				const float cut = MIN(k.amount, xb.border_rect.size.y);
				xb.border_rect.size.y -= cut;
				if (journal && cut > 0.0f) {
					McUndo u;
					u.kind = McUndo::RESIZE;
					u.box = x;
					u.d = Vector2(0.0f, cut);
					journal->push_back(u);
				}
				const BoxId parent = xb.parent;
				if (parent == INVALID_BOX) {
					break;
				}
				const bool top_level = parent == box;
				for (BoxId c = top_level ? p_first : ctx.b(parent).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
					shift_after(c, k, x);
					if (top_level && c == p_last) {
						break;
					}
				}
				x = parent;
			}
		}
		auto phys = [&](float p_y) {
			float shrunk = 0.0f;
			for (uint32_t i = 0; i < r_fill.shrinks.size(); i++) {
				if (r_fill.shrinks[i].at <= p_y + MC_EPS) {
					shrunk += r_fill.shrinks[i].amount;
				}
			}
			return p_y - shrunk;
		};
		const uint32_t cols = r_fill.starts.size();
		for (uint32_t i = 0; i < cols; i++) {
			r_fill.starts[i] = phys(r_fill.starts[i]);
		}
		for (uint32_t r = 0; r < r_fill.band_runs.size(); r++) {
			const McBandRun &run = r_fill.band_runs[r];
			const McBand &bd = bands[run.band];
			for (uint32_t i = 0; i < bd.items.size(); i++) {
				ItemPlace ip;
				ip.stretch = bd.items[i].nat_bottom >= bd.bottom - MC_EPS;
				ip.global = &r_fill.starts;
				ip.last_col = run.first_col + (int)run.starts[i].size() - 1;
				ip.band_end = phys(bd.bottom);
				ip.starts.resize(cols);
				for (uint32_t c = 0; c < cols; c++) {
					if ((int)c < run.first_col) {
						ip.starts[c] = r_fill.starts[c];
					} else if (c - run.first_col < run.starts[i].size()) {
						const float v = run.starts[i][c - run.first_col];
						ip.starts[c] = v == INFINITY ? INFINITY : phys(v);
					} else {
						ip.starts[c] = INFINITY;
					}
				}
				item_runs.insert(bd.items[i].id, ip);
			}
		}
	}

	void place(BoxId p_id) {
		const ItemPlace *ip = item_runs.is_empty() ? nullptr : item_runs.getptr(p_id);
		const LocalVector<float> *saved_starts = starts;
		const LocalVector<float> *saved_edges = edge_starts;
		const ItemPlace *saved_item = band_item;
		if (ip) {
			starts = &ip->starts;
			edge_starts = ip->global;
		}
		band_item = ip;
		place_inner(p_id);
		band_item = saved_item;
		starts = saved_starts;
		edge_starts = saved_edges;
	}

	// The margins under the last children of the part of p_id above a spanner, through the ones that are split too.
	float split_trailing_margin(BoxId p_id) {
		float sum = 0.0f;
		for (int depth = 0; depth < 64; depth++) {
			const Box &bx = ctx.b(p_id);
			if (bx.has_inline_children) {
				break;
			}
			const BoxId c = last_in_flow(p_id);
			if (c == INVALID_BOX) {
				break;
			}
			sum += MAX(0.0f, ctx.b(c).margin.bottom);
			if (!(ctx.b(c).mc_cut & 2)) {
				break;
			}
			p_id = c;
		}
		return sum;
	}

	void place_inner(BoxId p_id) {
		const ItemPlace *self_item = band_item;
		Rect2 uni;
		Box &bx = ctx.b(p_id);
		const float top = bx.border_rect.position.y;
		const float h = bx.border_rect.size.y;
		const int k0 = col_of(top);
		int k1 = h > MC_EPS ? MAX(k0, col_of(top + h - 3.0f * MC_EPS)) : k0;
		if (self_item && self_item->stretch) {
			// An item stretched to the band has a piece in every column the band does, empty once its content has ended (as in Chrome).
			k1 = MAX(k1, self_item->last_col);
		}
		const bool nested = monolithic(p_id) && nested_split(p_id);
		// A part of a box a spanner splits is always placed piece by piece: the boxes after the part are not its to shift as a whole.
		if ((k0 == k1 && bx.mc_cut == 0) || (monolithic(p_id) && !nested)) {
			ctx.shift_subtree(p_id, delta(k0), false);
			note_shift(p_id, delta(k0));
			return;
		}
		// The block spans a break: one rectangle per column, and what is inside goes where it starts.
		const Rect2 whole = bx.border_rect;
		Vector<InlineFragment> frags;
		LocalVector<Vector2> piece_deltas;
		const Vector<InlineFragment> pieces = bx.block_fragments;
		if (!pieces.is_empty()) {
			// Already cut over the columns of a container nested in this one: each piece goes to the column it is in (the rows of that
			// container end where this container's columns do).
			for (int j = 0; j < pieces.size(); j++) {
				InlineFragment f = pieces[j];
				const Vector2 d = delta(col_of(f.border_rect.position.y + MC_EPS));
				f.border_rect.position += d;
				piece_deltas.push_back(d);
				uni = frags.is_empty() ? f.border_rect : uni.merge(f.border_rect);
				frags.push_back(f);
			}
		}
		for (int k = k0; pieces.is_empty() && k <= k1; k++) {
			InlineFragment f;
			const Vector2 d = delta(k);
			// A piece that carries on from the column before starts at the column's top, below the edges its cloned ancestors repeat there
			// (the content's own shift, delta(), counts the edges of all of them); one that carries on past this column stops above the
			// edges its cloned ancestors repeat at the bottom.
			float anc_top, anc_bottom;
			clone_ancestor_edges(p_id, k, anc_top, anc_bottom);
			// The part of a box below a `column-span: all` starts at the top of the columns: the margin of its first child is inside it.
			const float t = k == k0 && !(bx.mc_cut & 1) ? top + d.y : column_top(k) + anc_top;
			const float col_bottom = column_bottom(k);
			float bot = k == k1 ? top + h + d.y : MAX(col_bottom - anc_bottom, t);
			if (k == k1 && (bx.mc_cut & 2)) {
				// The part of a box above a `column-span: all` carries on below it: its last piece takes in the margins under its last
				// descendants (they are not collapsed out of a box that goes on), as far as the column goes.
				bot = MAX(t, MIN(bot + split_trailing_margin(p_id), MAX(col_bottom - anc_bottom, t)));
			}
			if (k == k1 && bot > col_bottom + MC_EPS && bot - col_bottom <= trail_slack + MC_EPS && t < col_bottom) {
				bot = col_bottom;
			}
			if (self_item && k == k1 && k == self_item->last_col) {
				// An item of a band ends with the band: a stretched one where the band ends in its last column, the others at most there.
				const LocalVector<float> *own = starts;
				starts = self_item->global;
				const float pb = self_item->band_end + delta(k).y;
				starts = own;
				bot = self_item->stretch ? pb : MIN(bot, pb);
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
		if (nested) {
			// The column rules of the nested container: each belongs to the row it is in.
			McUndo ru;
			ru.kind = McUndo::RULES;
			ru.box = p_id;
			for (int i = 0; i < after.column_rules.size(); i++) {
				const Vector2 d = delta(col_of(after.column_rules[i].position.y + MC_EPS));
				after.column_rules.write[i].position += d;
				ru.v.push_back(d);
			}
			if (journal && !ru.v.is_empty()) {
				journal->push_back(ru);
			}
		}
		if (journal) {
			McUndo un;
			un.kind = McUndo::FRAG;
			un.box = p_id;
			un.v = piece_deltas;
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
			case McUndo::RESIZE: {
				bx.border_rect.size.y += u.d.y;
			} break;
			case McUndo::RULES: {
				for (int k = 0; k < (int)u.v.size() && k < bx.column_rules.size(); k++) {
					bx.column_rules.write[k].position -= u.v[k];
				}
			} break;
			case McUndo::FRAG: {
				if (u.v.is_empty()) {
					bx.block_fragments.clear();
				} else {
					// Pieces that were cut before (by a nested container's columns) go back where they were.
					for (int k = 0; k < (int)u.v.size() && k < bx.block_fragments.size(); k++) {
						bx.block_fragments.write[k].border_rect.position -= u.v[k];
					}
				}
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

uint32_t FlowCtx::mc_plan_key(BoxId p_box) {
	if (tree.mc_plan.is_empty()) {
		return 0;
	}
	const McPlan *plan = tree.mc_plan.getptr(p_box);
	if (!plan) {
		return 0;
	}
	// The plan is the one of the multicol container this box is nested in, nothing else's.
	for (BoxId a = b(p_box).parent; a != INVALID_BOX; a = b(a).parent) {
		const Box &ab = b(a);
		if (ab.type == BOX_BLOCK_CONTAINER && ab.style && ab.style->is_multicol()) {
			return a == plan->owner ? plan->key : 0;
		}
	}
	return 0;
}

namespace {

uint32_t mc_plan_hash(const LocalVector<float> &p_rows) {
	uint32_t h = 2166136261u;
	for (uint32_t i = 0; i < p_rows.size(); i++) {
		int32_t v = (int32_t)Math::round(p_rows[i] * 64.0f);
		h = (h ^ (uint32_t)v) * 16777619u;
	}
	return h | 1u;
}

bool mc_rows_equal(const LocalVector<float> &p_a, const LocalVector<float> &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (uint32_t i = 0; i < p_a.size(); i++) {
		if (Math::abs(p_a[i] - p_b[i]) > 0.02f) {
			return false;
		}
	}
	return true;
}

} // namespace

// Lays out the content of a multicol container in columns. Returns the content height.
float FlowCtx::layout_multicol(BoxId p_box, float p_content_left, float p_content_top, float p_content_width, float p_cb_height, float p_max_content_h, bool &r_empty) {
	tree.has_columns = true;
	MulticolState mc(*this, p_box);
	Box &bx = b(p_box);
	const ComputedStyle &s = *bx.style;
	bx.block_fragments.clear();
	bx.column_rules.clear();
	r_empty = true;

	const float W = MAX(0.0f, p_content_width);
	float gap = s.column_gap.kind == Length::FIXED ? MAX(0.0f, s.column_gap.resolve(W)) : s.font_size;
	int n = 0;
	float cw = 0.0f;
	if (s.grid().column_width.kind == Length::AUTO) {
		n = MAX(1, s.grid().column_count);
		cw = MAX(0.0f, (W - gap * (float)(n - 1)) / (float)n);
	} else {
		const float want = MAX(1.0f / 64.0f, s.grid().column_width.px);
		int fit = MAX(1, (int)Math::floor((W + gap) / (want + gap)));
		n = s.grid().column_count > 0 ? MIN(s.grid().column_count, fit) : fit;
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
	// Nested in another multicol container whose columns cut across this one: the rows of columns it has (McPlan).
	LocalVector<float> plan_rows;
	if (mc_plan_key(p_box) != 0) {
		plan_rows = tree.mc_plan.getptr(p_box)->rows;
		mc.plan_rows = &plan_rows;
	}
	LocalVector<BoxId> old_planned;
	if (const LocalVector<BoxId> *op = tree.mc_planned.getptr(p_box)) {
		old_planned = *op;
	}
	LocalVector<BoxId> planned_now;
	// The rows a container nested in this one has are searched for from none (the answer need not be one that is reached from where
	// an earlier layout stopped, and an incremental layout must give what a layout from scratch does): the plans made before are
	// dropped and what they shaped is laid out again.
	bool restart = false;
	for (BoxId plan_box : old_planned) {
		const McPlan *pl = tree.mc_plan.getptr(plan_box);
		if (pl && pl->owner == p_box) {
			restart = restart || mc_plan_key(plan_box) != 0;
			tree.mc_plan.erase(plan_box);
		}
	}
	float first_min = 0.0f;
	bool saw_spanner = false;

	// What the last layout did to the content is taken back first: the cache keeps the geometry of a box in the one tall flow, and
	// what is inside has been moved into its columns since. (Inline content directly in the container is laid out again whole.)
	const bool saved_cache = eng.cache_enabled;
	// The content is moved into its columns after it is laid out in the one tall flow, so what a box was given earlier in this pass is not
	// what it holds now: nothing in here is answered from the memo of a layout from scratch (layout_engine.cpp cache_lookup()).
	struct MemoOff {
		LayoutEngine &e;
		bool saved;
		explicit MemoOff(LayoutEngine &p_e) :
				e(p_e), saved(p_e.pass_memo) { e.pass_memo = false; }
		~MemoOff() { e.pass_memo = saved; }
	} memo_off(eng);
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
		LocalVector<float> row_top_v;
		LocalVector<float> row_h_v;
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

	// Decides the plans of the multicol containers nested in the run c..last, from the columns just made (p_fill): one whose
	// content p_mc's columns cut across is laid out in rows of columns that end where those columns do. True when a plan changed, so
	// the run has to be laid out again.
	auto plan_nested = [&](MulticolState &p_mc, const McFill &p_fill, BoxId p_c, BoxId p_last, const LocalVector<BoxId> &p_old, LocalVector<BoxId> &r_now) -> bool {
		bool changed = false;
		auto in_run = [&](BoxId p_n) {
			BoxId top_child = p_n;
			while (top_child != INVALID_BOX && b(top_child).parent != p_box) {
				top_child = b(top_child).parent;
			}
			for (BoxId k = p_c; k != INVALID_BOX; k = b(k).next_sibling) {
				if (k == top_child) {
					return true;
				}
				if (k == p_last) {
					break;
				}
			}
			return false;
		};
		LocalVector<BoxId> seen;
		seen = p_mc.nested_seen;
		for (BoxId plan_box : seen) {
			const Box &nb = b(plan_box);
			const float top = nb.border_rect.position.y + nb.border.top + nb.padding.top;
			const float bottom = nb.border_rect.position.y + nb.border_rect.size.y - nb.border.bottom - nb.padding.bottom;
			LocalVector<float> want;
			const LocalVector<float> &st = p_fill.starts;
			const int k0 = p_mc.col_of(top + MC_EPS);
			if (k0 + 1 < (int)st.size() && st[k0 + 1] < bottom - MC_EPS && st[k0 + 1] > top + MC_EPS) {
				// The first row fills what is left of the column it starts in (the cut is at the column's limit, which a plan already
				// in effect makes the end of its first row: the limit is what the column was given, not where this plan cut).
				want.push_back(MAX(st[k0 + 1] - top, st[k0] - p_fill.tops[k0] + p_mc.col_height(k0) - top));
				for (int k = k0 + 1; k < (int)st.size(); k++) {
					want.push_back(MAX(0.0f, p_mc.col_height(k) - p_fill.tops[k]));
				}
			}
			LocalVector<float> have;
			if (mc_plan_key(plan_box) != 0) {
				have = tree.mc_plan.getptr(plan_box)->rows;
			}
			if (!mc_rows_equal(want, have)) {
				changed = true;
				if (want.is_empty()) {
					tree.mc_plan.erase(plan_box);
				} else {
					McPlan pl;
					pl.owner = p_box;
					pl.rows = want;
					pl.key = mc_plan_hash(want);
					tree.mc_plan.insert(plan_box, pl);
				}
			}
			if (!want.is_empty()) {
				r_now.push_back(plan_box);
			}
		}
		// Plans this container made for containers that are no longer in the flow it cuts.
		for (BoxId plan_box : p_old) {
			if (!in_run(plan_box) || seen.has(plan_box)) {
				continue;
			}
			const McPlan *pl = tree.mc_plan.getptr(plan_box);
			if (pl && pl->owner == p_box) {
				changed = changed || mc_plan_key(plan_box) != 0;
				tree.mc_plan.erase(plan_box);
			}
		}
		return changed;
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
		first_min = MAX(0.0f, (cands.is_empty() ? end : cands[0].prev_end) - p_content_top);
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
		BoxId in_span = INVALID_BOX; // the spanner inside c that the run starts after: c's part below it
		// A spanner across the whole width, between two runs: laid out under what came before.
		auto lay_spanner = [&](BoxId p_span) {
			saw_spanner = true;
			FloatContext fc;
			BlockMargins m;
			bool run_empty = true;
			const float h = layout_run(p_span, p_span, p_content_left, W, cursor, fc, m, run_empty, false);
			if (Math::is_nan(first_bl)) {
				first_bl = run_first_bl;
			}
			if (!Math::is_nan(run_last_bl)) {
				last_bl = run_last_bl;
			}
			cursor += h;
			r_empty = false;
		};
		while (c != INVALID_BOX) {
			if (UpdateBudget::exceeded()) {
				break;
			}
			if (in_span == INVALID_BOX && mc.is_spanner(c)) {
				lay_spanner(c);
				c = b(c).next_sibling;
				continue;
			}
			// A run of children up to the next spanner.
			// It also ends at a spanner inside one of the children (that child is then in the run up to the spanner, and again after it).
			BoxId last = c;
			BoxId out_span = mc.find_nested_spanner(c, in_span);
			for (BoxId k = b(c).next_sibling; k != INVALID_BOX && out_span == INVALID_BOX; k = b(k).next_sibling) {
				if (mc.is_spanner(k)) {
					break;
				}
				last = k;
				out_span = mc.find_nested_spanner(k, INVALID_BOX);
			}
			const bool split = in_span != INVALID_BOX || out_span != INVALID_BOX;
			if (split) {
				// The boxes that spanners inside them split are shown cut in two: this run holds the part above out_span of the last, and
				// the part under in_span of the first. They are laid out with no cache (the cache does not know what part it is asked for).
				if (c == last) {
					mc.split_apply(c, in_span, out_span);
				} else {
					if (in_span != INVALID_BOX) {
						mc.split_apply(c, in_span, INVALID_BOX);
					}
					if (out_span != INVALID_BOX) {
						mc.split_apply(last, INVALID_BOX, out_span);
					}
				}
			}
			const BoxId after = b(last).next_sibling;
			bool run_empty = true;
			const float y0 = cursor;
			float end = y0;
			float avail = INFINITY;
			if (p_cb_height >= 0.0f) {
				avail = MAX(0.0f, p_cb_height - (y0 - p_content_top));
			} else if (p_max_content_h >= 0.0f) {
				avail = MAX(0.0f, p_max_content_h - (y0 - p_content_top));
			}
			McFill fill;
			float hcol = 0.0f;
			// A container nested in this one is laid out in rows of columns when this one's columns cut across it, which depends on where
			// they cut: the run is laid out again (without the cache, the rows are not in its key) until the rows are the ones the cuts
			// give. Table rows a cut passes through align their cells to the top, which also depends on the cuts: the marks of the last
			// layout are cleared first (an incremental layout starts where one from scratch does), and a change of marks lays the run out
			// once more.
			mc.mark_cut_rows(c, last, LocalVector<float>());
			for (int pass = 0;; pass++) {
				FloatContext fc;
				BlockMargins m;
				run_empty = true;
				if (pass > 0 || restart || split) {
					eng.cache_enabled = false;
				}
				const float h = layout_run(c, last, p_content_left, mc.col_width, y0, fc, m, run_empty, true);
				end = y0 + h;
				if (!fc.floats.is_empty()) {
					end = MAX(end, fc.max_bottom());
				}
				const float end_full = end;
				LocalVector<McCandidate> cands;
				mc.trail_slack = MIN(mc.trailing_spacing(last), MAX(0.0f, end_full - y0));
				end = end_full - mc.trail_slack;
				mc.nested_seen.clear();
				mc.bands.clear();
				mc.collect_sequence(c, last, false, cands);
				if (sets.is_empty()) {
					first_min = MAX(0.0f, (cands.is_empty() ? end : cands[0].prev_end) - p_content_top);
				}
				// Chrome's first guess for the height of balanced columns counts the border-spacing under the last row of a table that ends
				// the set too, as it counts the margin after the last block: neither takes room in a column.
				hcol = mc.arrange(s, cands, y0, end, MAX(0.0f, m.bottom.value()) + mc.trail_slack, avail, after == INVALID_BOX && out_span == INVALID_BOX, fill);
				const bool marks_changed = mc.rows_seen && mc.mark_cut_rows(c, last, fill.starts); // (the walk above found no table row: there is nothing to mark)
				const bool replanned = plan_nested(mc, fill, c, last, old_planned, planned_now);
				if (pass >= 6 || (!replanned && !marks_changed)) {
					break;
				}
			}
			eng.cache_enabled = saved_cache;
			mc.apply_bands(c, last, fill);
			for (BoxId k = c;; k = b(k).next_sibling) {
				mc.place(k);
				if (k == last) {
					break;
				}
			}
			mc.item_runs.clear();
			if (mc.trail_slack > 0.0f) {
				mc.trim_trailing(last, mc.trail_slack);
			}
			if (split) {
				mc.split_merge();
				mc.split_restore();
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
			if (out_span != INVALID_BOX) {
				lay_spanner(out_span);
				c = last;
				in_span = out_span;
			} else {
				c = after;
				in_span = INVALID_BOX;
			}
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
	if (planned_now.is_empty()) {
		tree.mc_planned.erase(p_box);
	} else {
		tree.mc_planned.insert(p_box, planned_now);
	}
	{
		// What a container this one is nested in needs to know of it (see MulticolState::collect_nested()).
		McNested info;
		info.first_min = first_min;
		info.single_set = sets.size() == 1 && !saw_spanner;
		if (!sets.is_empty()) {
			const SetOut &so = sets[sets.size() - 1];
			if (so.wrap_n > 0 && !so.row_top_v.is_empty()) {
				for (uint32_t i = 0; i < so.row_h_v.size(); i++) {
					info.rows.push_back(so.row_h_v[i]);
				}
				info.rows.push_back(so.last_row_h);
			} else {
				info.rows.push_back(so.height);
			}
		}
		tree.mc_nested.insert(p_box, info);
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
					const int row = (int)k / so.wrap_n;
					// The last row's rule is as tall as the set is under the rows before it (a set that is the last one in the container
					// is as tall as its column-height, whatever its columns were balanced to).
					float row_off = 0.0f;
					if (!so.row_top_v.is_empty()) {
						row_off = so.row_top_v[MIN((uint32_t)row, so.row_top_v.size() - 1)];
						height = (int)k >= so.last_row_first ? so.height - row_off : so.row_h_v[MIN((uint32_t)row, so.row_h_v.size() - 1)];
					} else {
						row_off = (float)row * so.row_pitch;
						height = (int)k >= so.last_row_first ? so.height - row_off : so.col_h_full;
					}
					top += row_off;
				}
				float cx = 0.0f;
				if (mc.rtl) {
					cx = p_content_left + mc.dx(col) + mc.col_width + gap * 0.5f;
				} else {
					cx = p_content_left + mc.dx(col) - gap * 0.5f;
				}
				const Rect2 rule(cx - rw * 0.5f, top, rw, height);
				// column-rule-break: none: the rule of a column gap carries on through the gap between the rows of columns (the other
				// values, and normal, break it there, as Chrome 159 paints them).
				bool joined = false;
				if (s.grid().column_rule_break == 0 && so.wrap_n > 0) {
					for (int q = xb.column_rules.size() - 1; q >= 0 && !joined; q--) {
						Rect2 &prev = xb.column_rules.write[q];
						const float gap_between = rule.position.y - (prev.position.y + prev.size.y);
						if (Math::abs(prev.position.x - rule.position.x) < 0.01f && gap_between >= -0.01f && gap_between <= mc.s_row_gap + 0.01f) {
							prev.size.y = rule.position.y + rule.size.y - prev.position.y;
							joined = true;
						}
					}
				}
				if (!joined) {
					xb.column_rules.push_back(rule);
				}
			}
		}
	}
	return MAX(0.0f, cursor - p_content_top);
}

} // namespace HtmlUI
