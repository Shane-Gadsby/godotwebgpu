/**************************************************************************/
/*  grid_layout.cpp                                                       */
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

#include "flexgrid_common.h"
#include "layout_work_stats.h"

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/pair.h"
#include "core/templates/sort_array.h"

// Grid layout: CSS Grid Layout Module Level 2 (the Level 1 algorithms): section 7.2 (explicit grid, repeat(), auto-fill and
// auto-fit), section 8 (placement and the auto-placement algorithm), section 11 (the track sizing algorithm), section 10
// (alignment of items and tracks), section 9 (absolutely positioned items) and section 6.6 (the automatic minimum size).
// The structure follows Taffy's src/compute/grid (MIT, https://github.com/DioxusLabs/taffy) and Ladybird's
// Libraries/LibWeb/Layout/GridFormattingContext.cpp (BSD-2-Clause); the code is written for this box tree and the shared
// LayoutEngine helpers and rounds to Chrome's 1/64 px LayoutUnit. Subgrid (CSS Grid 2) and masonry (CSS Grid 3) are below.
//
// Axis 0 is the inline axis (columns, x), axis 1 the block axis (rows, y). Coordinates inside the grid are logical in the
// inline axis (start = inline-start); right-to-left containers are mirrored when boxes are placed.

namespace HtmlUI {

namespace {

using namespace FlexGrid;

static constexpr float INF = INFINITY;

struct Track {
	enum Fn : uint8_t {
		FIXED,
		AUTO,
		MIN_CONTENT,
		MAX_CONTENT,
		FLEX,
		FIT_CONTENT,
	};
	Fn min_fn = AUTO;
	Fn max_fn = AUTO;
	float min_v = 0.0f; // FIXED: px
	float max_v = 0.0f; // FIXED: px, FLEX: the fr factor, FIT_CONTENT: the limit in px (INF when unresolvable)
	float base = 0.0f;
	float limit = 0.0f;
	float size = 0.0f;
	float pos = 0.0f;
	float gutter_after = 0.0f;
	bool collapsed = false;
	bool is_flex() const { return max_fn == FLEX; }
};

struct Edge {
	enum Kind : uint8_t {
		AUTO,
		LINE,
		SPAN
	};
	Kind kind = AUTO;
	int line = 0; // 0-based line index in the explicit grid (may be negative or past the end)
	int span = 1;
	StringName name; // SPAN with a name
};

struct GridItem {
	BoxId id = INVALID_BOX;
	int order = 0;
	int index = 0;
	bool def[2] = { false, false };
	bool sub[2] = { false, false }; // a grid container that is a subgrid in this axis: its own items size the tracks instead of it
	int start[2] = { 0, 0 }; // first line, 0-based (after placement: in the implicit grid)
	int span[2] = { 1, 1 };
	float m[4] = {};
	bool am[4] = {};
	AxisPos align[2] = { POS_STRETCH, POS_STRETCH };
	bool placed = false;
	float used_w = -1.0f;
	float used_h = -1.0f;
	float content_h = -1.0f; // border-box height of the content at used_w, -1 until measured
	float off_first = 0.0f; // baselines from the border box top
	float off_last = 0.0f;
	float shim_top = 0.0f;
	float shim_bottom = 0.0f;
	float x_off = 0.0f; // border box offset inside the grid area (logical x, y)
	float y_off = 0.0f;
	float xm[4] = {}; // extra margin on the sides of a subgrid's first and last tracks: the subgrid's own margin, border and padding
	bool virt = false; // an item of a subgrid, standing in for it while this grid's tracks are sized
	int end(int p_ax) const { return start[p_ax] + span[p_ax]; }
};

struct GridItemOrder {
	const LocalVector<GridItem> *items;
	bool operator()(int p_a, int p_b) const {
		const GridItem &a = (*items)[p_a];
		const GridItem &b = (*items)[p_b];
		return a.order != b.order ? a.order < b.order : a.index < b.index;
	}
};

struct GridItemSpan {
	const LocalVector<GridItem> *items;
	int axis;
	bool operator()(int p_a, int p_b) const {
		const GridItem &a = (*items)[p_a];
		const GridItem &b = (*items)[p_b];
		return a.span[axis] != b.span[axis] ? a.span[axis] < b.span[axis] : a.index < b.index;
	}
};

struct Occupancy {
	static constexpr int64_t MAX_CELLS = 16 * 1024 * 1024;
	int cols = 0;
	int rows = 0;
	LocalVector<uint8_t> cells;
	void ensure(int p_cols, int p_rows) {
		if (p_cols <= cols && p_rows <= rows) {
			return;
		}
		// A table beyond this many cells is not made (an item at line 10000 in both axes would ask for 100 MB): what lies outside
		// the table counts as free, so only the auto-placement of items near such an item loses its overlap check.
		const int nc = MAX(p_cols, cols);
		// Rows double only when they are what ran out: a new column alone must not (items filling a row one at a time grew the
		// rows by 2x per column, so a grid of 27 columns asked for a 3 GB occupancy table).
		const int nr = p_rows > rows ? MAX(p_rows, MAX(rows * 2, 4)) : MAX(rows, 4);
		if ((int64_t)nc * nr > MAX_CELLS) {
			WARN_PRINT_ONCE("HtmlView: a grid has items so far apart that its cells are not all tracked; items placed automatically may overlap them.");
			return;
		}
		LocalVector<uint8_t> n;
		n.resize((uint32_t)nc * nr);
		for (uint32_t i = 0; i < n.size(); i++) {
			n[i] = 0;
		}
		for (int r = 0; r < rows; r++) {
			for (int c = 0; c < cols; c++) {
				n[(uint32_t)r * nc + c] = cells[(uint32_t)r * cols + c];
			}
		}
		cells = n;
		cols = nc;
		rows = nr;
	}
	bool overlaps(int p_c, int p_r, int p_cs, int p_rs) const {
		for (int r = p_r; r < p_r + p_rs && r < rows; r++) {
			for (int c = p_c; c < p_c + p_cs && c < cols; c++) {
				if (cells[(uint32_t)r * cols + c]) {
					return true;
				}
			}
		}
		return false;
	}
	void mark(int p_c, int p_r, int p_cs, int p_rs) {
		ensure(p_c + p_cs, p_r + p_rs);
		for (int r = MAX(p_r, 0); r < p_r + p_rs && r < rows; r++) {
			for (int c = MAX(p_c, 0); c < p_c + p_cs && c < cols; c++) {
				cells[(uint32_t)r * cols + c] = 1;
			}
		}
	}
};

// What a parent grid hands a subgrid for one axis (CSS Grid 2 section 2): the sizes of the tracks it spans, with the gaps the
// subgrid asked for taken out of them, and what the lines are called. The parent registers it for the box while it lays it out.
struct SubgridImport {
	LocalVector<float> sizes;
	Vector<Vector<StringName>> names; // sizes.size() + 1 lines
	float gap = 0.0f; // the gap between the subgrid's tracks (its own, else the parent's)
	float edge_start = 0.0f; // margin, border and padding of the subgrid at the start of the axis: items in the first track keep clear of it
	float edge_end = 0.0f;
};
static HashMap<BoxId, SubgridImport> g_subgrid_imports[2];

struct Expanded {
	LocalVector<GridTrackSize> tracks;
	LocalVector<Vector<StringName>> lines; // tracks.size() + 1
	int auto_start = -1;
	int auto_count = 0;
	bool auto_fit = false;
};

// The size a track contributes to counting auto-repetitions (CSS Grid 7.2.3.2): its max if definite, else its min.
static float fixed_breadth(const GridTrackSize &p_track, float p_basis) {
	auto fixed = [&](const Length &p_len, float &r_out) {
		if (p_len.kind == Length::FIXED && !(p_len.has_percent() && p_basis < 0.0f)) {
			r_out = MAX(0.0f, p_len.resolve(p_basis));
			return true;
		}
		return false;
	};
	float v = 0.0f;
	switch (p_track.kind) {
		case GridTrackSize::LENGTH:
			return fixed(p_track.min, v) ? v : 0.0f;
		case GridTrackSize::FLEX:
			return 0.0f;
		case GridTrackSize::MINMAX:
			if (!p_track.max_is_fr && fixed(p_track.max, v)) {
				return v;
			}
			return fixed(p_track.min, v) ? v : 0.0f;
		case GridTrackSize::FIT_CONTENT:
			return fixed(p_track.min, v) ? v : 0.0f;
	}
	return 0.0f;
}

static void merge_names(Vector<StringName> &r_into, const Vector<StringName> &p_from) {
	for (const StringName &n : p_from) {
		r_into.push_back(n);
	}
}

// Expands repeat() and collects the line names of one axis's template. p_avail is the content size (-1: indefinite).
static void expand_template(const GridTrackList &p_list, float p_avail, float p_gap, Expanded &r_out) {
	if (p_list.none) {
		return;
	}
	int auto_index = -1;
	for (int i = 0; i < p_list.repeats.size(); i++) {
		if (p_list.repeats[i].kind != GridRepeat::COUNT) {
			auto_index = i;
			break;
		}
	}
	int auto_n = 1;
	if (auto_index >= 0 && p_avail >= 0.0f) {
		float nonrep = 0.0f;
		int nonrep_count = 0;
		for (const GridTrackEntry &t : p_list.tracks) {
			nonrep += fixed_breadth(t.size, p_avail);
			nonrep_count++;
		}
		for (int i = 0; i < p_list.repeats.size(); i++) {
			const GridRepeat &r = p_list.repeats[i];
			if (r.kind != GridRepeat::COUNT) {
				continue;
			}
			for (int k = 0; k < r.count; k++) {
				for (const GridTrackEntry &t : r.tracks) {
					nonrep += fixed_breadth(t.size, p_avail);
					nonrep_count++;
				}
			}
		}
		const GridRepeat &ar = p_list.repeats[auto_index];
		float rep_sum = 0.0f;
		const int rep_len = ar.tracks.size();
		for (const GridTrackEntry &t : ar.tracks) {
			rep_sum += fixed_breadth(t.size, p_avail);
		}
		if (rep_len > 0 && rep_sum + p_gap > 0.0f) {
			auto total = [&](int n) {
				return nonrep + n * rep_sum + p_gap * MAX(0.0f, (float)(nonrep_count + n * rep_len - 1));
			};
			while (auto_n < 10000 && total(auto_n + 1) <= p_avail + 0.001f) {
				auto_n++;
			}
		}
	}
	Vector<StringName> pending;
	auto emit_track = [&](const GridTrackEntry &p_entry) {
		Vector<StringName> names = pending;
		merge_names(names, p_entry.line_names_before);
		r_out.lines.push_back(names);
		pending.clear();
		r_out.tracks.push_back(p_entry.size);
	};
	bool auto_used = false;
	auto emit_repeat = [&](int p_index) {
		const GridRepeat &rep = p_list.repeats[p_index];
		int count = rep.count;
		if (rep.kind != GridRepeat::COUNT) {
			if (!auto_used && p_index == auto_index) {
				count = auto_n;
				auto_used = true;
				r_out.auto_start = r_out.tracks.size();
				r_out.auto_count = count * rep.tracks.size();
				r_out.auto_fit = rep.kind == GridRepeat::AUTO_FIT;
			} else {
				count = 1;
			}
		}
		for (int k = 0; k < count; k++) {
			for (const GridTrackEntry &t : rep.tracks) {
				emit_track(t);
			}
			merge_names(pending, rep.trailing_line_names);
		}
	};
	for (int i = 0; i <= p_list.tracks.size(); i++) {
		for (int r = 0; r < p_list.repeats.size(); r++) {
			if (p_list.repeats[r].insert_index == i || (i == p_list.tracks.size() && p_list.repeats[r].insert_index > i)) {
				emit_repeat(r);
			}
		}
		if (i < p_list.tracks.size()) {
			emit_track(p_list.tracks[i]);
		}
	}
	Vector<StringName> last = pending;
	merge_names(last, p_list.trailing_line_names);
	r_out.lines.push_back(last);
}

class GridLayout {
public:
	LayoutEngine &e;
	BoxId id;
	const ComputedStyle &style;
	bool rtl = false;
	ContainerSizes cs;
	bool intrinsic = false; // an intrinsic size query: no container size, nothing is laid out

	float gap[2] = { 0.0f, 0.0f };
	Expanded exp[2];
	int explicit_count[2] = { 0, 0 };
	int offset[2] = { 0, 0 };
	int count[2] = { 0, 0 };
	LocalVector<Track> tracks[2];
	LocalVector<Vector<StringName>> line_names[2];
	HashMap<StringName, LocalVector<int>> lines_by_name[2];
	LocalVector<GridItem> items;
	LocalVector<BoxId> out_of_flow;
	float content_size[2] = { -1.0f, -1.0f };
	bool sub_axis[2] = { false, false }; // this container is a subgrid in the axis and has the parent's tracks for it
	SubgridImport import_[2];

	GridLayout(LayoutEngine &p_engine, BoxId p_id) :
			e(p_engine), id(p_id), style(*p_engine.box(p_id).style) {}

	// ---- Setup ----
	void prepare();
	void collect_items();
	void resolve_alignment(GridItem &p_it);
	void build_names();
	Edge edge_of(const GridLine &p_line, bool p_start, int p_ax);
	void resolve_axis(const Edge &p_s, const Edge &p_e, int p_ax, bool &r_def, int &r_start, int &r_span);
	bool nth_named(int p_ax, const StringName &p_name, int p_n, int &r_line);
	void place_items();
	void fetch_imports();
	void apply_subgrid_edges(uint32_t p_from = 0);
	void mark_subgrid_items();
	void make_import(const GridItem &p_it, int p_ax, bool p_placeholder, SubgridImport &r_out);
	void append_virtual_items(int p_ax);
	void build_tracks(int p_ax);
	void compute_gutters(int p_ax);

	// ---- Item sizes ----
	float margin_sum(const GridItem &p_it, int p_ax) const { return p_ax == 0 ? p_it.m[1] + p_it.m[3] : p_it.m[0] + p_it.m[2]; }
	float inner_gaps(int p_ax, int p_first, int p_end) const;
	bool crosses_flex(const GridItem &p_it, int p_ax) const;
	bool auto_min_applicable(const GridItem &p_it, int p_ax) const;
	float measure_content_height(GridItem &p_it);
	float contribution(GridItem &p_it, int p_ax, int p_kind); // 0 min-content, 1 max-content, 2 minimum; outer
	void resolve_inline(GridItem &p_it, float p_area_w);
	void resolve_block(GridItem &p_it, float p_area_h);

	// ---- Track sizing ----
	void distribute(int p_ax, int p_first, int p_end, float p_contribution, const LocalVector<uint8_t> &p_affected, const LocalVector<uint8_t> &p_prefer, bool p_flex_weights, bool p_to_limit, LocalVector<float> &r_incurred);
	float find_fr(int p_ax, int p_first, int p_end, float p_space);
	void size_axis(int p_ax, float p_avail, bool p_max_content);
	void stretch_auto_tracks(int p_ax, float p_final_avail);
	void position_tracks(int p_ax, float p_inner);
	void record_used_tracks();
	float tracks_total(int p_ax) const;
	float clamp_content(int p_ax, float p_value);

	// ---- Output ----
	Rect2 item_area(const GridItem &p_it, const Vector2 &p_content_origin) const;
	float line_edge(int p_ax, int p_line, bool p_as_start) const;
	void place_out_of_flow(const Vector2 &p_content_origin);
	void set_baselines();

	void run(const AvailableSpace &p_space, float p_cb_w, float p_cb_h);
	void run_masonry(float p_cb_h);
	void run_masonry_rows(float p_cb_h);
	float intrinsic_width(bool p_max, float *r_other = nullptr);
};

// ---------------------------------------------------------------- Setup

void GridLayout::resolve_alignment(GridItem &p_it) {
	const Box &b = e.box(p_it.id);
	const ComputedStyle &s = *b.style;
	// Form controls are not replaced elements to Chrome's grid: an <input> or <button> with an auto size stretches.
	bool form_control = false;
	if (b.node != INVALID_NODE && e.get_dom().is_alive(b.node) && e.get_dom().get(b.node).type == NODE_ELEMENT) {
		const StringName &tag = e.get_dom().get(b.node).tag;
		form_control = tag == SNAME("input") || tag == SNAME("button") || tag == SNAME("select") || tag == SNAME("textarea");
	}
	// Only a replaced element has a natural aspect ratio that keeps `normal` from stretching: Chrome stretches a plain box that
	// merely sets aspect-ratio (and derives the other size from the stretched one).
	const bool replaced_like = !form_control && b.type == BOX_REPLACED;
	for (int ax = 0; ax < 2; ax++) {
		const AlignValue &v = ax == 0 ? (s.justify_self.value == ALIGN_AUTO ? style.justify_items : s.justify_self) : (s.align_self.value == ALIGN_AUTO ? style.align_items : s.align_self);
		Alignment a = v.value;
		if (a == ALIGN_LEFT) {
			a = rtl ? ALIGN_END : ALIGN_START;
		} else if (a == ALIGN_RIGHT) {
			a = rtl ? ALIGN_START : ALIGN_END;
		}
		if (a == ALIGN_NORMAL || a == ALIGN_AUTO) {
			p_it.align[ax] = replaced_like ? POS_START : POS_STRETCH;
			continue;
		}
		AxisInfo info;
		info.horizontal = ax == 0;
		p_it.align[ax] = map_alignment(a, info);
		if (ax == 0 && (p_it.align[ax] == POS_BASELINE || p_it.align[ax] == POS_LAST_BASELINE)) {
			p_it.align[ax] = POS_START;
		}
	}
}

void GridLayout::collect_items() {
	LocalVector<GridItem> unsorted;
	for (BoxId c = e.box(id).first_child; c != INVALID_BOX; c = e.box(c).next_sibling) {
		const ComputedStyle &s = *e.box(c).style;
		if (s.position == POSITION_ABSOLUTE || s.position == POSITION_FIXED) {
			out_of_flow.push_back(c);
			continue;
		}
		GridItem it;
		it.id = c;
		it.index = (int)unsorted.size();
		it.order = s.order;
		e.resolve_box_edges(c, cs.content_w >= 0.0f ? cs.content_w : 0.0f);
		const Box &cb = e.box(c);
		it.m[0] = cb.margin.top;
		it.m[1] = cb.margin.right;
		it.m[2] = cb.margin.bottom;
		it.m[3] = cb.margin.left;
		for (int i = 0; i < 4; i++) {
			it.am[i] = s.margin[i].is_auto();
			if (it.am[i]) {
				it.m[i] = 0.0f;
			}
		}
		unsorted.push_back(it);
	}
	LocalVector<int> idx;
	bool sorted = true;
	for (uint32_t i = 0; i < unsorted.size(); i++) {
		idx.push_back((int)i);
		if (i > 0 && unsorted[i].order < unsorted[i - 1].order) {
			sorted = false;
		}
	}
	if (!sorted) {
		GridItemOrder cmp = { &unsorted };
		SortArray<int, GridItemOrder> sorter;
		sorter.compare = cmp;
		sorter.sort(idx.ptr(), idx.size());
	}
	for (int i : idx) {
		items.push_back(unsorted[i]);
	}
	for (GridItem &it : items) {
		resolve_alignment(it);
	}
}

void GridLayout::build_names() {
	for (int ax = 0; ax < 2; ax++) {
		line_names[ax].clear();
		for (const Vector<StringName> &n : exp[ax].lines) {
			line_names[ax].push_back(n);
		}
		while ((int)line_names[ax].size() < explicit_count[ax] + 1) {
			line_names[ax].push_back(Vector<StringName>());
		}
	}
	// Implicit named lines from grid-template-areas: `name-start` and `name-end` (CSS Grid 7.3).
	const GridTemplateAreas &areas = style.grid().grid_template_areas;
	if (areas.columns > 0 && areas.rows > 0) {
		HashMap<StringName, Rect2i> rects;
		for (int r = 0; r < areas.rows; r++) {
			for (int c = 0; c < areas.columns; c++) {
				const StringName &n = areas.cells[r * areas.columns + c];
				if (n == StringName()) {
					continue;
				}
				HashMap<StringName, Rect2i>::Iterator it = rects.find(n);
				if (!it) {
					rects.insert(n, Rect2i(c, r, 1, 1));
				} else {
					Rect2i &rc = it->value;
					const int x1 = MAX(rc.position.x + rc.size.x, c + 1);
					const int y1 = MAX(rc.position.y + rc.size.y, r + 1);
					rc.position.x = MIN(rc.position.x, c);
					rc.position.y = MIN(rc.position.y, r);
					rc.size = Size2i(x1 - rc.position.x, y1 - rc.position.y);
				}
			}
		}
		for (const KeyValue<StringName, Rect2i> &kv : rects) {
			const String base = String(kv.key);
			const StringName s_name = StringName(base + "-start");
			const StringName e_name = StringName(base + "-end");
			line_names[0][kv.value.position.x].push_back(s_name);
			line_names[0][kv.value.position.x + kv.value.size.x].push_back(e_name);
			line_names[1][kv.value.position.y].push_back(s_name);
			line_names[1][kv.value.position.y + kv.value.size.y].push_back(e_name);
		}
	}
	for (int ax = 0; ax < 2; ax++) {
		lines_by_name[ax].clear();
		for (uint32_t i = 0; i < line_names[ax].size(); i++) {
			for (const StringName &n : line_names[ax][i]) {
				lines_by_name[ax][n].push_back((int)i);
			}
		}
	}
}

// The n-th line with a name, counted from the start (n > 0) or the end (n < 0). Lines past the explicit grid count as having
// every name (CSS Grid 8.3.1); the return value says whether enough named lines really existed.
bool GridLayout::nth_named(int p_ax, const StringName &p_name, int p_n, int &r_line) {
	const int E = explicit_count[p_ax];
	HashMap<StringName, LocalVector<int>>::Iterator it = lines_by_name[p_ax].find(p_name);
	const int found = it ? (int)it->value.size() : 0;
	if (p_n > 0) {
		if (p_n <= found) {
			r_line = it->value[p_n - 1];
			return true;
		}
		r_line = E + (p_n - found);
		return false;
	}
	const int k = -p_n;
	if (k <= found) {
		r_line = it->value[found - k];
		return true;
	}
	r_line = -(k - found);
	return false;
}

Edge GridLayout::edge_of(const GridLine &p_line, bool p_start, int p_ax) {
	Edge r;
	const int E = explicit_count[p_ax];
	switch (p_line.kind) {
		case GridLine::AUTO:
			return r;
		case GridLine::SPAN:
			r.kind = Edge::SPAN;
			r.span = MAX(1, p_line.value == 0 ? 1 : p_line.value);
			r.name = p_line.name;
			return r;
		case GridLine::LINE: {
			if (p_line.value == 0) {
				return r;
			}
			r.kind = Edge::LINE;
			if (p_line.name == StringName()) {
				r.line = p_line.value > 0 ? p_line.value - 1 : E + 1 + p_line.value;
			} else {
				nth_named(p_ax, p_line.name, p_line.value, r.line);
			}
			return r;
		}
		case GridLine::NAMED: {
			r.kind = Edge::LINE;
			const StringName area = StringName(String(p_line.name) + (p_start ? "-start" : "-end"));
			int l = 0;
			if (lines_by_name[p_ax].has(area) && nth_named(p_ax, area, 1, l)) {
				r.line = l;
			} else {
				nth_named(p_ax, p_line.name, 1, r.line);
			}
			return r;
		}
	}
	return r;
}

// CSS Grid 8.3.1: from the two edges of one axis to a definite start and a span, or an auto position with a span.
void GridLayout::resolve_axis(const Edge &p_s, const Edge &p_e, int p_ax, bool &r_def, int &r_start, int &r_span) {
	r_def = false;
	r_start = 0;
	r_span = 1;
	Edge s = p_s;
	Edge en = p_e;
	if (s.kind == Edge::SPAN && en.kind == Edge::SPAN) {
		en.kind = Edge::AUTO; // Two spans: the one for the end is dropped.
	}
	if (s.kind == Edge::LINE && en.kind == Edge::LINE) {
		int a = s.line, b = en.line;
		if (a == b) {
			b = a + 1;
		}
		if (a > b) {
			SWAP(a, b);
		}
		r_def = true;
		r_start = a;
		r_span = b - a;
	} else if (s.kind == Edge::LINE && en.kind == Edge::SPAN) {
		r_def = true;
		r_start = s.line;
		r_span = en.span;
		if (en.name != StringName()) {
			// span n <name>: up to the n-th line with that name after the start line.
			HashMap<StringName, LocalVector<int>>::Iterator it = lines_by_name[p_ax].find(en.name);
			int seen = 0;
			int end_line = -1;
			if (it) {
				for (int l : it->value) {
					if (l > s.line && ++seen == en.span) {
						end_line = l;
						break;
					}
				}
			}
			if (end_line < 0) {
				const int have = it ? seen : 0;
				end_line = MAX(s.line, explicit_count[p_ax]) + (en.span - have);
			}
			r_span = MAX(1, end_line - s.line);
		}
	} else if (s.kind == Edge::SPAN && en.kind == Edge::LINE) {
		r_def = true;
		r_span = s.span;
		if (s.name != StringName()) {
			HashMap<StringName, LocalVector<int>>::Iterator it = lines_by_name[p_ax].find(s.name);
			int seen = 0;
			int start_line = INT32_MIN;
			if (it) {
				for (int i = (int)it->value.size() - 1; i >= 0; i--) {
					if (it->value[i] < en.line && ++seen == s.span) {
						start_line = it->value[i];
						break;
					}
				}
			}
			if (start_line == INT32_MIN) {
				start_line = MIN(en.line, 0) - (s.span - seen);
			}
			r_span = MAX(1, en.line - start_line);
		}
		r_start = en.line - r_span;
	} else if (s.kind == Edge::LINE) {
		r_def = true;
		r_start = s.line;
		r_span = 1;
	} else if (en.kind == Edge::LINE) {
		r_def = true;
		r_start = en.line - 1;
		r_span = 1;
	} else if (s.kind == Edge::SPAN) {
		r_span = s.span;
	} else if (en.kind == Edge::SPAN) {
		r_span = en.span;
	}
}

// CSS Grid 8.5: the auto-placement algorithm.
void GridLayout::place_items() {
	const int major = (style.grid().grid_auto_flow & GRID_AUTO_FLOW_COLUMN) ? 0 : 1; // the axis the cursor wraps along
	const int minor = 1 - major;
	const bool dense = (style.grid().grid_auto_flow & GRID_AUTO_FLOW_DENSE) != 0;

	int min_start[2] = { 0, 0 };
	for (GridItem &it : items) {
		const ComputedStyle &s = *e.box(it.id).style;
		const GridLine *starts[2] = { &s.grid_column_start, &s.grid_row_start };
		const GridLine *ends[2] = { &s.grid_column_end, &s.grid_row_end };
		for (int ax = 0; ax < 2; ax++) {
			resolve_axis(edge_of(*starts[ax], true, ax), edge_of(*ends[ax], false, ax), ax, it.def[ax], it.start[ax], it.span[ax]);
			if (it.def[ax]) {
				min_start[ax] = MIN(min_start[ax], it.start[ax]);
			}
		}
	}
	for (int ax = 0; ax < 2; ax++) {
		offset[ax] = -min_start[ax];
		count[ax] = explicit_count[ax] + offset[ax];
	}
	for (GridItem &it : items) {
		for (int ax = 0; ax < 2; ax++) {
			if (it.def[ax]) {
				it.start[ax] += offset[ax];
				count[ax] = MAX(count[ax], it.end(ax));
			}
		}
		if (!it.def[minor]) {
			count[minor] = MAX(count[minor], it.span[minor]);
		}
	}

	Occupancy occ;
	auto overlaps = [&](const GridItem &p_it, int p_major_pos, int p_minor_pos) {
		int pos[2] = {};
		pos[major] = p_major_pos;
		pos[minor] = p_minor_pos;
		return occ.overlaps(pos[0], pos[1], p_it.span[0], p_it.span[1]);
	};
	auto mark = [&](const GridItem &p_it) {
		occ.mark(p_it.start[0], p_it.start[1], p_it.span[0], p_it.span[1]);
		count[0] = MAX(count[0], p_it.end(0));
		count[1] = MAX(count[1], p_it.end(1));
	};

	// Step 1: items with a definite position in both axes.
	for (GridItem &it : items) {
		if (it.def[0] && it.def[1]) {
			it.placed = true;
			mark(it);
		}
	}
	// Step 2: items locked to a major line (a row when filling rows).
	HashMap<int, int> cursor_minor;
	for (GridItem &it : items) {
		if (it.placed || !it.def[major] || it.def[minor]) {
			continue;
		}
		int c = 0;
		if (!dense) {
			HashMap<int, int>::Iterator cit = cursor_minor.find(it.start[major]);
			c = cit ? cit->value : 0;
		}
		while (overlaps(it, it.start[major], c)) {
			c++;
		}
		it.start[minor] = c;
		it.placed = true;
		mark(it);
		if (!dense) {
			cursor_minor[it.start[major]] = c + it.span[minor];
		}
	}
	// Step 3 and 4: everything else, with the auto-placement cursor.
	int cm = 0;
	int cn = 0;
	for (GridItem &it : items) {
		if (it.placed) {
			continue;
		}
		if (it.def[minor]) {
			if (dense) {
				cm = 0;
			} else if (it.start[minor] < cn) {
				cm++;
			}
			cn = it.start[minor];
			while (overlaps(it, cm, cn)) {
				cm++;
			}
			it.start[major] = cm;
		} else {
			if (dense) {
				cm = 0;
				cn = 0;
			}
			while (true) {
				if (cn + it.span[minor] <= count[minor]) {
					if (!overlaps(it, cm, cn)) {
						break;
					}
					cn++;
				} else {
					cm++;
					cn = 0;
				}
			}
			it.start[major] = cm;
			it.start[minor] = cn;
		}
		it.placed = true;
		mark(it);
	}
}

void GridLayout::build_tracks(int p_ax) {
	const float basis = content_size[p_ax];
	const Vector<GridTrackSize> &autos = p_ax == 0 ? style.grid().grid_auto_columns : style.grid().grid_auto_rows;
	GridTrackSize default_auto;
	default_auto.kind = GridTrackSize::LENGTH;
	default_auto.min = Length::make(Length::AUTO);
	default_auto.max = Length::make(Length::AUTO);
	const int tcount = (int)exp[p_ax].tracks.size();
	tracks[p_ax].clear();
	auto fn_of = [&](const Length &p_len, Track::Fn &r_fn, float &r_v) {
		switch (p_len.kind) {
			case Length::FIXED:
				if (p_len.has_percent() && basis < 0.0f) {
					r_fn = Track::AUTO;
				} else {
					r_fn = Track::FIXED;
					r_v = MAX(0.0f, p_len.resolve(basis));
					if (p_len.has_percent()) {
						// A percentage track is a LayoutUnit in Chrome: 1/64 px, floored.
						r_v = Math::floor(r_v * 64.0f + 0.001f) / 64.0f;
					}
				}
				break;
			case Length::MIN_CONTENT:
				r_fn = Track::MIN_CONTENT;
				break;
			case Length::MAX_CONTENT:
				r_fn = Track::MAX_CONTENT;
				break;
			default:
				r_fn = Track::AUTO;
				break;
		}
	};
	for (int i = 0; i < count[p_ax]; i++) {
		const int j = i - offset[p_ax];
		GridTrackSize def;
		if (j >= 0 && j < tcount) {
			def = exp[p_ax].tracks[j];
		} else if (autos.is_empty()) {
			def = default_auto;
		} else {
			const int n = autos.size();
			const int k = j < 0 ? (((j % n) + n) % n) : ((j - tcount) % n);
			def = autos[k];
		}
		Track t;
		switch (def.kind) {
			case GridTrackSize::LENGTH:
				fn_of(def.min, t.min_fn, t.min_v);
				t.max_fn = t.min_fn;
				t.max_v = t.min_v;
				break;
			case GridTrackSize::FLEX:
				t.min_fn = Track::AUTO;
				t.max_fn = Track::FLEX;
				t.max_v = def.fr;
				break;
			case GridTrackSize::MINMAX:
				fn_of(def.min, t.min_fn, t.min_v);
				if (def.max_is_fr) {
					t.max_fn = Track::FLEX;
					t.max_v = def.fr;
				} else {
					fn_of(def.max, t.max_fn, t.max_v);
				}
				break;
			case GridTrackSize::FIT_CONTENT:
				t.min_fn = Track::AUTO;
				t.max_fn = Track::FIT_CONTENT;
				t.max_v = INF;
				if (def.min.kind == Length::FIXED && !(def.min.has_percent() && basis < 0.0f)) {
					t.max_v = MAX(0.0f, def.min.resolve(basis));
				}
				break;
		}
		if (t.min_fn == Track::FLEX) {
			t.min_fn = Track::AUTO;
		}
		tracks[p_ax].push_back(t);
	}
	// auto-fit: tracks of the auto repetition with no item in them collapse.
	if (exp[p_ax].auto_fit && exp[p_ax].auto_start >= 0) {
		for (int k = 0; k < exp[p_ax].auto_count; k++) {
			const int ti = offset[p_ax] + exp[p_ax].auto_start + k;
			bool used = false;
			for (const GridItem &it : items) {
				if (it.start[p_ax] <= ti && ti < it.end(p_ax)) {
					used = true;
					break;
				}
			}
			if (!used) {
				Track &t = tracks[p_ax][ti];
				t.collapsed = true;
				t.min_fn = t.max_fn = Track::FIXED;
				t.min_v = t.max_v = 0.0f;
			}
		}
	}
	compute_gutters(p_ax);
}

// Gutters between tracks; a collapsed track takes one of its two gutters with it (CSS Grid 7.2.3.2).
void GridLayout::compute_gutters(int p_ax) {
	LocalVector<Track> &T = tracks[p_ax];
	int last_live = -1;
	for (int i = 0; i < (int)T.size(); i++) {
		if (!T[i].collapsed) {
			last_live = i;
		}
	}
	for (int i = 0; i < (int)T.size(); i++) {
		T[i].gutter_after = (T[i].collapsed || i >= last_live || i == (int)T.size() - 1) ? 0.0f : gap[p_ax];
	}
}

// A subgrid in an axis (its template says `subgrid` and its parent registered the tracks) takes them: fixed tracks of the
// parent's sizes, with each line named by the parent's names for it and the subgrid's own.
void GridLayout::fetch_imports() {
	for (int ax = 0; ax < 2; ax++) {
		sub_axis[ax] = false;
		const GridTrackList &list = ax == 0 ? style.grid().grid_template_columns : style.grid().grid_template_rows;
		if (!list.subgrid) {
			continue;
		}
		const SubgridImport *imp = g_subgrid_imports[ax].getptr(id);
		if (!imp) {
			continue;
		}
		import_[ax] = *imp;
		sub_axis[ax] = true;
		gap[ax] = imp->gap;
	}
}

void GridLayout::prepare() {
	layout_work().grid_setups++;
	rtl = style.direction == DIRECTION_RTL;
	for (int ax = 0; ax < 2; ax++) {
		const GridTrackList &list = ax == 0 ? style.grid().grid_template_columns : style.grid().grid_template_rows;
		exp[ax] = Expanded();
		if (sub_axis[ax]) {
			const SubgridImport &imp = import_[ax];
			for (uint32_t i = 0; i < imp.sizes.size(); i++) {
				GridTrackSize t;
				t.kind = GridTrackSize::LENGTH;
				t.min = Length::make_px(imp.sizes[i]);
				t.max = t.min;
				exp[ax].tracks.push_back(t);
			}
			// The line names: the parent's, then the subgrid's own list (and its repeat(auto-fill) for the lines left over).
			for (uint32_t i = 0; i <= imp.sizes.size(); i++) {
				Vector<StringName> names = (int)i < imp.names.size() ? imp.names[i] : Vector<StringName>();
				int own = (int)i;
				if (own < list.tracks.size()) {
					merge_names(names, list.tracks[own].line_names_before);
				} else if (!list.repeats.is_empty() && !list.repeats[0].tracks.is_empty()) {
					const GridRepeat &rep = list.repeats[0];
					const int k = (own - list.tracks.size()) % rep.tracks.size();
					merge_names(names, rep.tracks[k].line_names_before);
				}
				exp[ax].lines.push_back(names);
			}
			explicit_count[ax] = (int)exp[ax].tracks.size();
			continue;
		}
		expand_template(list, content_size[ax], gap[ax], exp[ax]);
		explicit_count[ax] = (int)exp[ax].tracks.size();
	}
	const GridTemplateAreas &areas = style.grid().grid_template_areas;
	explicit_count[0] = MAX(explicit_count[0], areas.columns);
	explicit_count[1] = MAX(explicit_count[1], areas.rows);
	build_names();
	collect_items();
	place_items();
	apply_subgrid_edges();
	mark_subgrid_items();
	build_tracks(0);
	build_tracks(1);
}

// An item of a subgrid that touches the start or end of the subgrid's tracks keeps clear of the subgrid's own margin, border and
// padding: they count as extra margin of the item (CSS Grid 2 section 2).
void GridLayout::apply_subgrid_edges(uint32_t p_from) {
	for (int ax = 0; ax < 2; ax++) {
		if (!sub_axis[ax]) {
			continue;
		}
		const int start_side = ax == 0 ? (rtl ? 1 : 3) : 0;
		const int end_side = ax == 0 ? (rtl ? 3 : 1) : 2;
		const int n = (int)import_[ax].sizes.size();
		for (uint32_t ii = p_from; ii < items.size(); ii++) {
			GridItem &it = items[ii];
			if (it.start[ax] <= 0 && it.end(ax) > 0) {
				it.xm[start_side] += import_[ax].edge_start;
				it.m[start_side] += import_[ax].edge_start;
			}
			if (it.end(ax) >= n && it.start[ax] < n) {
				it.xm[end_side] += import_[ax].edge_end;
				it.m[end_side] += import_[ax].edge_end;
			}
		}
	}
}

// A grid item that is itself a grid container with `subgrid` in an axis: the tracks of the axis are this grid's, and its own
// items are what sizes them.
void GridLayout::mark_subgrid_items() {
	for (GridItem &it : items) {
		const Box &b = e.box(it.id);
		if (b.type != BOX_GRID || !b.style) {
			continue;
		}
		it.sub[0] = b.style->grid().grid_template_columns.subgrid && !style.grid().grid_template_columns.masonry;
		it.sub[1] = b.style->grid().grid_template_rows.subgrid && !style.grid().grid_template_rows.masonry;
	}
}

// What a subgrid gets for one axis: the sizes of the tracks it spans in this grid (CSS Grid 2: a gap of its own replaces ours, the
// difference going into the tracks next to it), and the edges it keeps clear of. p_placeholder: only the count of tracks and
// the names matter (the subgrid is being asked where its items go, before the tracks are sized).
void GridLayout::make_import(const GridItem &p_it, int p_ax, bool p_placeholder, SubgridImport &r_out) {
	const Box &b = e.box(p_it.id);
	const ComputedStyle &s = *b.style;
	const int first = p_it.start[p_ax];
	const int n = p_it.span[p_ax];
	r_out = SubgridImport();
	float gs = gap[p_ax];
	{
		const Length &gl = p_ax == 0 ? s.column_gap : s.row_gap;
		if (gl.kind != Length::NORMAL) {
			const float basis = p_ax == 0 ? (p_it.used_w >= 0.0f ? p_it.used_w - style_pb(s, true) : -1.0f) : (p_it.used_h >= 0.0f ? p_it.used_h - style_pb(s, false) : -1.0f);
			gs = snap(resolve_px(gl, basis));
		}
	}
	r_out.gap = gs;
	for (int i = 0; i < n; i++) {
		const int ti = first + i;
		float sz = 0.0f;
		if (!p_placeholder && ti >= 0 && ti < (int)tracks[p_ax].size()) {
			sz = tracks[p_ax][ti].size;
			const float half = (gap[p_ax] - gs) * 0.5f;
			sz += half * ((i > 0 ? 1.0f : 0.0f) + (i < n - 1 ? 1.0f : 0.0f));
			sz = MAX(0.0f, sz);
		}
		r_out.sizes.push_back(sz);
	}
	// The parent's names for the lines the subgrid spans.
	for (int i = 0; i <= n; i++) {
		const int li = first + i;
		Vector<StringName> names;
		if (li >= 0 && li < (int)line_names[p_ax].size()) {
			names = line_names[p_ax][li];
		}
		r_out.names.push_back(names);
	}
	const bool horizontal = p_ax == 0;
	const float bp_start = horizontal ? (rtl ? b.border.right + b.padding.right : b.border.left + b.padding.left) : b.border.top + b.padding.top;
	const float bp_end = horizontal ? (rtl ? b.border.left + b.padding.left : b.border.right + b.padding.right) : b.border.bottom + b.padding.bottom;
	r_out.edge_start = bp_start + p_it.m[horizontal ? (rtl ? 1 : 3) : 0];
	r_out.edge_end = bp_end + p_it.m[horizontal ? (rtl ? 3 : 1) : 2];
}

// The items of each subgrid in an axis, as items of this grid: where they sit in this grid's tracks, what they contribute.
void GridLayout::append_virtual_items(int p_ax) {
	const uint32_t real = items.size();
	for (uint32_t i = 0; i < real; i++) {
		if (!items[i].sub[p_ax]) {
			continue;
		}
		const GridItem sub_item = items[i];
		const Box &sb = e.box(sub_item.id);
		e.resolve_box_edges(sub_item.id, cs.content_w >= 0.0f ? cs.content_w : 0.0f);
		GridLayout nested(e, sub_item.id);
		nested.intrinsic = true;
		nested.cs.pbh = style_pb(*sb.style, true);
		nested.cs.pbv = style_pb(*sb.style, false);
		nested.cs.content_w = sub_item.used_w >= 0.0f ? MAX(0.0f, sub_item.used_w - nested.cs.pbh) : -1.0f;
		nested.cs.content_h = -1.0f;
		nested.content_size[0] = nested.cs.content_w;
		nested.content_size[1] = -1.0f;
		nested.gap[0] = snap(resolve_px(nested.style.column_gap, nested.cs.content_w));
		nested.gap[1] = snap(resolve_px(nested.style.row_gap, -1.0f));
		// Where its items go depends on how many lines it spans: tell it before it places them. The other axis keeps the tracks it has
		// when this one is already sized, so that the widths the items get are the ones they will be laid out at.
		SubgridImport placeholder;
		make_import(sub_item, p_ax, true, placeholder);
		g_subgrid_imports[p_ax][sub_item.id] = placeholder;
		const int other = 1 - p_ax;
		const bool other_sub = sub_item.sub[other] && other == 0 && tracks[0].size() > 0 && p_ax == 1 && !g_subgrid_imports[other].has(sub_item.id);
		if (other_sub) {
			SubgridImport cols;
			make_import(sub_item, other, false, cols);
			g_subgrid_imports[other][sub_item.id] = cols;
		}
		nested.fetch_imports();
		nested.prepare();
		{
			// A subgrid inside it (any depth) sizes the same tracks: its items count as items of the nested grid first.
			bool deeper = false;
			for (const GridItem &ni : nested.items) {
				deeper = deeper || ni.sub[p_ax];
			}
			if (deeper) {
				nested.append_virtual_items(p_ax);
			}
		}
		if (p_ax == 1) {
			// The heights of its items depend on the widths they get: its columns (its own, or ours).
			for (int ax = 0; ax < 1; ax++) {
				nested.size_axis(ax, nested.cs.content_w, false);
				nested.stretch_auto_tracks(ax, nested.cs.content_w);
				nested.position_tracks(ax, nested.cs.content_w);
			}
			for (GridItem &ni : nested.items) {
				const Rect2 area = nested.item_area(ni, Vector2());
				nested.resolve_inline(ni, area.size.x);
			}
		}
		g_subgrid_imports[p_ax].erase(sub_item.id);
		if (other_sub) {
			g_subgrid_imports[other].erase(sub_item.id);
		}
		const int n = sub_item.span[p_ax];
		for (const GridItem &ni : nested.items) {
			if (ni.sub[p_ax]) {
				continue; // a subgrid inside it: its items stand in for it (appended above), it sizes nothing itself
			}
			GridItem v = ni;
			v.virt = true;
			v.sub[0] = v.sub[1] = false;
			const int rel = ni.start[p_ax] - nested.offset[p_ax];
			if (rel < 0 || rel + ni.span[p_ax] > n) {
				continue; // beyond the lines the subgrid spans: it sizes nothing here
			}
			v.start[p_ax] = sub_item.start[p_ax] + rel;
			v.def[p_ax] = true;
			v.placed = true;
			// The subgrid's own gap replaces ours between its tracks: the half of the difference that sits beside the item (on a side
			// that is not the edge of the subgrid) comes off what the item asks of our tracks.
			const float half = (gap[p_ax] - nested.gap[p_ax]) * 0.5f;
			if (half != 0.0f) {
				const int start_side = p_ax == 0 ? (rtl ? 1 : 3) : 0;
				const int end_side = p_ax == 0 ? (rtl ? 3 : 1) : 2;
				if (rel > 0) {
					v.m[start_side] -= half;
				}
				if (rel + ni.span[p_ax] < n) {
					v.m[end_side] -= half;
				}
			}
			items.push_back(v);
		}
	}
}

// ---------------------------------------------------------------- Item sizes

float GridLayout::inner_gaps(int p_ax, int p_first, int p_end) const {
	float g = 0.0f;
	for (int i = p_first; i < p_end - 1; i++) {
		g += tracks[p_ax][i].gutter_after;
	}
	return g;
}

bool GridLayout::crosses_flex(const GridItem &p_it, int p_ax) const {
	for (int i = p_it.start[p_ax]; i < p_it.end(p_ax); i++) {
		if (tracks[p_ax][i].is_flex()) {
			return true;
		}
	}
	return false;
}

// CSS Grid 6.6: the automatic minimum size only applies when the item spans a track with an auto min sizing function and,
// when it spans several, none of them is flexible.
bool GridLayout::auto_min_applicable(const GridItem &p_it, int p_ax) const {
	bool has_auto = false;
	for (int i = p_it.start[p_ax]; i < p_it.end(p_ax); i++) {
		if (tracks[p_ax][i].min_fn == Track::AUTO) {
			has_auto = true;
		}
	}
	if (!has_auto) {
		return false;
	}
	return p_it.span[p_ax] == 1 || !crosses_flex(p_it, p_ax);
}

float GridLayout::measure_content_height(GridItem &p_it) {
	if (p_it.content_h >= 0.0f) {
		return p_it.content_h;
	}
	layout_work().grid_height_measures++;
	const float w = p_it.used_w >= 0.0f ? p_it.used_w : e.max_content_width(p_it.id);
	p_it.content_h = snap(e.height_for_width(p_it.id, w));
	const Box &b = e.box(p_it.id);
	const float top = b.border_rect.position.y;
	p_it.off_first = Math::is_nan(b.first_baseline) ? p_it.content_h : b.first_baseline - top;
	p_it.off_last = Math::is_nan(b.last_baseline) ? p_it.off_first : b.last_baseline - top;
	return p_it.content_h;
}

// The outer size an item contributes to a track in one axis (CSS Grid 6.6, 11.5.1): kind 0 min-content contribution,
// 1 max-content contribution, 2 minimum contribution.
float GridLayout::contribution(GridItem &p_it, int p_ax, int p_kind) {
	layout_work().grid_contributions++;
	const Box &b = e.box(p_it.id);
	const ComputedStyle &s = *b.style;
	const float margins = margin_sum(p_it, p_ax);
	float size = 0.0f;
	if (p_ax == 0) {
		float w = length_to_border_box(e, p_it.id, s.width, true, -1.0f, -1.0f);
		// A definite preferred size is its own minimum contribution (CSS Grid 6.6): min-width: auto, overflow and the content do not lower it.
		if (p_kind == 2 && !(w >= 0.0f && s.width.kind == Length::FIXED)) {
			if (s.min_width.kind != Length::AUTO) {
				const float mv = length_to_border_box(e, p_it.id, s.min_width, true, -1.0f);
				return MAX(0.0f, mv) + margins;
			}
			const Overflow ov = s.overflow_x;
			if ((ov != OVERFLOW_VISIBLE && ov != OVERFLOW_CLIP) || !auto_min_applicable(p_it, 0)) {
				return margins;
			}
			const float content = e.min_content_width(p_it.id);
			float m = content;
			const float max_w = e.clamp_width(p_it.id, 1e9f, -1.0f);
			if (max_w < 1e8f) {
				m = MIN(m, max_w);
			}
			return m + margins;
		}
		if (w < 0.0f) {
			const float ratio = effective_ratio(b);
			const float h = length_to_border_box(e, p_it.id, s.height, false, -1.0f);
			if (ratio > 0.0f && h >= 0.0f) {
				w = transfer_size(b, ratio, h, true);
			} else {
				w = p_kind == 0 ? e.min_content_width(p_it.id) : e.max_content_width(p_it.id);
			}
		}
		size = e.clamp_width(p_it.id, w, -1.0f);
	} else {
		float h = length_to_border_box(e, p_it.id, s.height, false, -1.0f);
		if (p_kind == 2 && !(h >= 0.0f && s.height.kind == Length::FIXED)) {
			if (s.min_height.kind != Length::AUTO) {
				const float mv = length_to_border_box(e, p_it.id, s.min_height, false, -1.0f);
				return MAX(0.0f, mv) + margins;
			}
			const Overflow ov = s.overflow_y;
			if ((ov != OVERFLOW_VISIBLE && ov != OVERFLOW_CLIP) || !auto_min_applicable(p_it, 1)) {
				return margins + p_it.shim_top + p_it.shim_bottom;
			}
			const float content = measure_content_height(p_it);
			float m = content;
			const float max_h = e.clamp_height(p_it.id, 1e9f, -1.0f);
			if (max_h < 1e8f) {
				m = MIN(m, max_h);
			}
			return m + margins + p_it.shim_top + p_it.shim_bottom;
		}
		if (h < 0.0f) {
			const float ratio = effective_ratio(b);
			if (ratio > 0.0f && p_it.used_w >= 0.0f) {
				h = transfer_size(b, ratio, p_it.used_w, false);
			} else {
				h = measure_content_height(p_it);
			}
		}
		size = e.clamp_height(p_it.id, h, -1.0f);
		return size + margins + p_it.shim_top + p_it.shim_bottom;
	}
	return size + margins;
}

// The item's used border-box width and its offset in its grid area (CSS Grid 10.3, 6.x).
void GridLayout::resolve_inline(GridItem &p_it, float p_area_w) {
	e.resolve_box_edges(p_it.id, p_area_w);
	const Box &b = e.box(p_it.id);
	const ComputedStyle &s = *b.style;
	p_it.m[0] = b.margin.top;
	p_it.m[1] = b.margin.right;
	p_it.m[2] = b.margin.bottom;
	p_it.m[3] = b.margin.left;
	for (int i = 0; i < 4; i++) {
		if (p_it.am[i]) {
			p_it.m[i] = 0.0f;
		}
		p_it.m[i] += p_it.xm[i];
	}
	const float avail = MAX(0.0f, p_area_w - p_it.m[1] - p_it.m[3]);
	float w = length_to_border_box(e, p_it.id, s.width, true, p_area_w, avail);
	const bool auto_margin = p_it.am[1] || p_it.am[3];
	bool stretched = false;
	if (w < 0.0f) {
		if (p_it.align[0] == POS_STRETCH && !auto_margin) {
			w = avail;
			stretched = true;
		} else {
			const float ratio = effective_ratio(b);
			const float h = length_to_border_box(e, p_it.id, s.height, false, -1.0f);
			if (ratio > 0.0f && h >= 0.0f) {
				w = transfer_size(b, ratio, h, true);
			} else {
				w = MIN(MAX(e.min_content_width(p_it.id), avail), e.max_content_width(p_it.id));
			}
		}
	}
	w = snap(MAX(e.clamp_width(p_it.id, w, p_area_w), pb_horizontal(b)));
	(void)stretched;
	p_it.used_w = w;
	p_it.content_h = -1.0f; // The width may have changed since the last measurement.
	const float free = p_area_w - w - p_it.m[1] - p_it.m[3];
	if (auto_margin) {
		if (free > 0.0f) {
			const int n = (int)p_it.am[1] + (int)p_it.am[3];
			if (p_it.am[3]) {
				p_it.m[3] = snap(free / n);
			}
			if (p_it.am[1]) {
				p_it.m[1] = snap(free / n);
			}
		}
		p_it.x_off = p_it.m[3];
		return;
	}
	// Physical offset of the margin box from the area's left edge: start is the right edge when right-to-left.
	float off = 0.0f;
	switch (p_it.align[0]) {
		case POS_END:
			off = rtl ? 0.0f : free;
			break;
		case POS_CENTER:
			off = free / 2.0f;
			break;
		default:
			off = rtl ? free : 0.0f;
			break;
	}
	p_it.x_off = snap(off + p_it.m[3]);
}

void GridLayout::resolve_block(GridItem &p_it, float p_area_h) {
	const Box &b = e.box(p_it.id);
	const ComputedStyle &s = *b.style;
	const bool auto_margin = p_it.am[0] || p_it.am[2];
	float h = length_to_border_box(e, p_it.id, s.height, false, p_area_h);
	if (h < 0.0f) {
		if (p_it.align[1] == POS_STRETCH && !auto_margin) {
			h = MAX(0.0f, p_area_h - p_it.m[0] - p_it.m[2]);
		} else {
			const float ratio = effective_ratio(b);
			if (ratio > 0.0f) {
				h = transfer_size(b, ratio, p_it.used_w, false);
			} else {
				h = measure_content_height(p_it);
			}
		}
	}
	h = snap(MAX(e.clamp_height(p_it.id, h, p_area_h), pb_vertical(b)));
	p_it.used_h = h;
	const float free = p_area_h - h - p_it.m[0] - p_it.m[2] - p_it.shim_top - p_it.shim_bottom;
	if (auto_margin) {
		if (free > 0.0f) {
			const int n = (int)p_it.am[0] + (int)p_it.am[2];
			if (p_it.am[0]) {
				p_it.m[0] = snap(free / n);
			}
			if (p_it.am[2]) {
				p_it.m[2] = snap(free / n);
			}
		}
		p_it.y_off = p_it.m[0];
		return;
	}
	float off = 0.0f;
	switch (p_it.align[1]) {
		case POS_END:
			off = free;
			break;
		case POS_CENTER:
			off = free / 2.0f;
			break;
		case POS_BASELINE:
			off = p_it.shim_top;
			break;
		case POS_LAST_BASELINE:
			off = free + p_it.shim_top; // Aligned to the area's end by the shim below.
			break;
		default:
			break;
	}
	p_it.y_off = snap(off + p_it.m[0]);
}

// ---------------------------------------------------------------- Track sizing (CSS Grid 11)

// 11.5.1 "Distributing Extra Space Across Spanned Tracks".
void GridLayout::distribute(int p_ax, int p_first, int p_end, float p_contribution, const LocalVector<uint8_t> &p_affected, const LocalVector<uint8_t> &p_prefer, bool p_flex_weights, bool p_to_limit, LocalVector<float> &r_incurred) {
	const LocalVector<Track> &T = tracks[p_ax];
	float spanned = inner_gaps(p_ax, p_first, p_end);
	for (int i = p_first; i < p_end; i++) {
		spanned += p_to_limit ? (Math::is_inf(T[i].limit) ? T[i].base : T[i].limit) : T[i].base;
	}
	const float extra = p_contribution - spanned;
	if (extra <= 0.0001f) {
		return;
	}
	const int n = p_end - p_first;
	auto weight = [&](int k) {
		return p_flex_weights ? MAX(T[p_first + k].max_v, 0.0f) : 1.0f;
	};
	float free = extra;
	for (int pass = 0; pass <= n; pass++) {
		float wsum = 0.0f;
		for (int k = 0; k < n; k++) {
			if (!p_affected[k]) {
				continue;
			}
			const float cap = p_to_limit ? INF : (Math::is_inf(T[p_first + k].limit) ? INF : T[p_first + k].limit - T[p_first + k].base);
			if (cap - r_incurred[k] > 0.0001f) {
				wsum += weight(k);
			}
		}
		if (wsum <= 0.0f || free <= 0.0001f) {
			break;
		}
		float given = 0.0f;
		for (int k = 0; k < n; k++) {
			if (!p_affected[k]) {
				continue;
			}
			const float cap = p_to_limit ? INF : (Math::is_inf(T[p_first + k].limit) ? INF : T[p_first + k].limit - T[p_first + k].base);
			if (cap - r_incurred[k] <= 0.0001f) {
				continue;
			}
			const float share = free * weight(k) / wsum;
			const float add = MIN(share, cap - r_incurred[k]);
			r_incurred[k] += add;
			given += add;
		}
		free -= given;
		if (given <= 0.0001f) {
			break;
		}
	}
	if (free > 0.0001f) {
		// Beyond the limits: the preferred tracks, or all affected ones.
		bool any_pref = false;
		for (int k = 0; k < n; k++) {
			if (p_affected[k] && p_prefer[k]) {
				any_pref = true;
			}
		}
		float wsum = 0.0f;
		for (int k = 0; k < n; k++) {
			if (p_affected[k] && (!any_pref || p_prefer[k])) {
				wsum += weight(k);
			}
		}
		if (wsum > 0.0f) {
			for (int k = 0; k < n; k++) {
				if (p_affected[k] && (!any_pref || p_prefer[k])) {
					r_incurred[k] += free * weight(k) / wsum;
				}
			}
		}
	}
}

// 11.7.1 "Find the Size of an fr".
float GridLayout::find_fr(int p_ax, int p_first, int p_end, float p_space) {
	const LocalVector<Track> &T = tracks[p_ax];
	LocalVector<uint8_t> flexible;
	flexible.resize(p_end - p_first);
	for (int i = p_first; i < p_end; i++) {
		flexible[i - p_first] = T[i].is_flex() && !T[i].collapsed;
	}
	const float gaps = inner_gaps(p_ax, p_first, p_end);
	float hyp = 0.0f;
	for (int guard = 0; guard <= p_end - p_first; guard++) {
		float fixed = gaps;
		float sum = 0.0f;
		for (int i = p_first; i < p_end; i++) {
			if (flexible[i - p_first]) {
				sum += T[i].max_v;
			} else {
				fixed += T[i].base;
			}
		}
		if (sum < 1.0f) {
			sum = 1.0f;
		}
		hyp = MAX(0.0f, (p_space - fixed) / sum);
		bool restart = false;
		for (int i = p_first; i < p_end; i++) {
			if (flexible[i - p_first] && hyp * T[i].max_v < T[i].base) {
				flexible[i - p_first] = 0;
				restart = true;
			}
		}
		if (!restart) {
			break;
		}
	}
	return hyp;
}

float GridLayout::tracks_total(int p_ax) const {
	float t = 0.0f;
	for (const Track &tr : tracks[p_ax]) {
		t += tr.base + tr.gutter_after;
	}
	return t;
}

// Clamps a content-box size of the container in an axis by its min/max size (rows only: the width is decided before).
float GridLayout::clamp_content(int p_ax, float p_value) {
	if (p_ax == 1 && !intrinsic) {
		return e.clamp_height(id, p_value + cs.pbv, cs.cb_h) - cs.pbv;
	}
	return p_value;
}

// 11.7 as Blink quantises it, for a grid whose flexible tracks all take their fr share (none is held up by its content) in a
// definite space. Sizes are in 1/64 px (LayoutUnit). The flexible tracks are grouped into sets of adjacent identical ones; a set
// ends where the cumulative floor of (the size of an fr, a float, times the factors so far) says, the last set at the end of the
// space, and the tracks inside a set share its size by cumulative floors of the float32 quotient. This reproduces Chrome's tracks
// to the 1/64 px for fr lists with and without gaps and percentages (160 of 160 in the probe battery). Returns false, leaving the
// tracks alone, when the rule does not apply.
static bool expand_flex_as_blink(LocalVector<Track> &T, float p_avail, float p_fr) {
	const int n = (int)T.size();
	int64_t gutters = 0;
	int64_t fixed = 0;
	double factor_sum = 0.0;
	for (const Track &t : T) {
		gutters += (int64_t)Math::round(t.gutter_after * 64.0f);
		if (t.collapsed) {
			continue;
		}
		if (t.is_flex()) {
			if (!(t.max_v > 0.0f) || t.base > p_fr * t.max_v + 1.0f / 128.0f) {
				return false; // held up by its content: the track is not in the fr share
			}
			factor_sum += t.max_v;
		} else {
			fixed += (int64_t)Math::round(t.base * 64.0f);
		}
	}
	if (factor_sum < 1.0) {
		return false;
	}
	const int64_t avail = (int64_t)Math::floor(p_avail * 64.0f + 0.001f);
	const int64_t space = avail - gutters - fixed;
	if (space <= 0) {
		return false;
	}
	const float f = (float)((double)space / factor_sum);
	// The sets of adjacent flexible tracks with one definition.
	LocalVector<int> set_first;
	LocalVector<int> set_count;
	for (int i = 0; i < n; i++) {
		if (!T[i].is_flex() || T[i].collapsed) {
			continue;
		}
		if (!set_first.is_empty()) {
			const int first = set_first[set_first.size() - 1];
			if (first + set_count[set_count.size() - 1] == i && T[i].max_v == T[first].max_v && T[i].min_fn == T[first].min_fn && T[i].min_v == T[first].min_v) {
				set_count[set_count.size() - 1]++;
				continue;
			}
		}
		set_first.push_back(i);
		set_count.push_back(1);
	}
	double cumulative = 0.0;
	int64_t prev_end = 0;
	for (uint32_t k = 0; k < set_first.size(); k++) {
		const int c = set_count[k];
		cumulative += (double)T[set_first[k]].max_v * c;
		const int64_t end = k + 1 == set_first.size() ? space : (int64_t)Math::floor((double)f * cumulative);
		const int64_t size = end - prev_end;
		prev_end = end;
		const double per_track = (double)(float)((double)size / c);
		int64_t last = 0;
		for (int j = 1; j <= c; j++) {
			const int64_t at = (int64_t)Math::floor(per_track * j);
			Track &t = T[set_first[k] + j - 1];
			t.base = (float)(at - last) / 64.0f;
			t.limit = t.base;
			last = at;
		}
	}
	return true;
}

// 11.4 - 11.7: initial track sizes, intrinsic sizes, maximising, flexible tracks.
void GridLayout::size_axis(int p_ax, float p_avail, bool p_max_content) {
	LocalVector<Track> &T = tracks[p_ax];
	const int n = (int)T.size();
	if (n == 0) {
		return;
	}
	layout_work().grid_axes_sized++;
	layout_work().grid_tracks_sized += n;
	// The items of the subgrids in this axis size the tracks instead of the subgrids themselves.
	struct VirtualItems {
		LocalVector<GridItem> &items;
		uint32_t real;
		~VirtualItems() { items.resize(real); }
	} virtual_items = { items, items.size() };
	bool has_subgrid = false;
	for (const GridItem &it : items) {
		has_subgrid = has_subgrid || it.sub[p_ax];
	}
	if (has_subgrid) {
		append_virtual_items(p_ax);
	}
	for (Track &t : T) {
		t.base = t.min_fn == Track::FIXED ? t.min_v : 0.0f;
		t.limit = t.max_fn == Track::FIXED ? t.max_v : INF;
		if (t.limit < t.base) {
			t.limit = t.base;
		}
	}
	LocalVector<int> by_span;
	for (int i = 0; i < (int)items.size(); i++) {
		if (!items[i].sub[p_ax]) {
			by_span.push_back(i);
		}
	}
	{
		GridItemSpan cmp = { &items, p_ax };
		SortArray<int, GridItemSpan> sorter;
		sorter.compare = cmp;
		sorter.sort(by_span.ptr(), by_span.size());
	}

	// 11.5 step 2: items spanning a single track.
	LocalVector<float> acc_minimum, acc_minc, acc_maxc;
	LocalVector<uint8_t> has_item;
	for (int i = 0; i < n; i++) {
		acc_minimum.push_back(0.0f);
		acc_minc.push_back(0.0f);
		acc_maxc.push_back(0.0f);
		has_item.push_back(0);
	}
	for (int bi : by_span) {
		GridItem &it = items[bi];
		if (it.span[p_ax] != 1) {
			continue;
		}
		const int i = it.start[p_ax];
		if (T[i].collapsed) {
			continue;
		}
		has_item[i] = 1;
		// Only the contributions the track's functions read below (task 704): a track of a fixed size reads none of them, and an item of it is not
		// measured (a text item would build a paragraph for each, a stretched one would be laid out to find a height nobody reads).
		const Track &rt = T[i];
		if (rt.min_fn == Track::AUTO) {
			acc_minimum[i] = MAX(acc_minimum[i], contribution(it, p_ax, 2));
		}
		if (rt.min_fn == Track::MIN_CONTENT || rt.max_fn == Track::MIN_CONTENT) {
			acc_minc[i] = MAX(acc_minc[i], contribution(it, p_ax, 0));
		}
		if (rt.min_fn == Track::MAX_CONTENT || rt.max_fn == Track::MAX_CONTENT || rt.max_fn == Track::AUTO || rt.max_fn == Track::FIT_CONTENT) {
			acc_maxc[i] = MAX(acc_maxc[i], contribution(it, p_ax, 1));
		}
	}
	for (int i = 0; i < n; i++) {
		Track &t = T[i];
		if (t.collapsed) {
			continue;
		}
		switch (t.min_fn) {
			case Track::AUTO:
				t.base = MAX(t.base, acc_minimum[i]);
				break;
			case Track::MIN_CONTENT:
				t.base = MAX(t.base, acc_minc[i]);
				break;
			case Track::MAX_CONTENT:
				t.base = MAX(t.base, acc_maxc[i]);
				break;
			default:
				break;
		}
		if (has_item[i]) {
			switch (t.max_fn) {
				case Track::MIN_CONTENT:
					t.limit = acc_minc[i];
					break;
				case Track::MAX_CONTENT:
				case Track::AUTO:
					t.limit = acc_maxc[i];
					break;
				case Track::FIT_CONTENT:
					t.limit = MIN(acc_maxc[i], t.max_v);
					break;
				default:
					break;
			}
		} else if (t.max_fn == Track::FIT_CONTENT && !Math::is_inf(t.max_v)) {
			t.limit = INF;
		}
		if (t.limit < t.base) {
			t.limit = t.base;
		}
	}

	// 11.5 step 3: items spanning several tracks, smallest span first, not crossing flexible tracks.
	auto min_fn_intrinsic = [](Track::Fn f) { return f == Track::AUTO || f == Track::MIN_CONTENT || f == Track::MAX_CONTENT; };
	auto max_fn_intrinsic = [](Track::Fn f) { return f == Track::AUTO || f == Track::MIN_CONTENT || f == Track::MAX_CONTENT || f == Track::FIT_CONTENT; };
	auto max_fn_maxc = [](Track::Fn f) { return f == Track::AUTO || f == Track::MAX_CONTENT || f == Track::FIT_CONTENT; };
	int gi = 0;
	while (gi < (int)by_span.size()) {
		const int span = items[by_span[gi]].span[p_ax];
		int gend = gi;
		while (gend < (int)by_span.size() && items[by_span[gend]].span[p_ax] == span) {
			gend++;
		}
		if (span > 1) {
			for (int pass = 0; pass < 5; pass++) {
				LocalVector<float> planned;
				planned.resize(n);
				for (int i = 0; i < n; i++) {
					planned[i] = 0.0f;
				}
				for (int k = gi; k < gend; k++) {
					GridItem &it = items[by_span[k]];
					if (crosses_flex(it, p_ax)) {
						continue;
					}
					const int first = it.start[p_ax];
					const int end = it.end(p_ax);
					LocalVector<uint8_t> affected, prefer;
					for (int i = first; i < end; i++) {
						const Track &t = T[i];
						bool a = false, p = false;
						if (!t.collapsed) {
							switch (pass) {
								case 0:
									a = min_fn_intrinsic(t.min_fn);
									p = max_fn_intrinsic(t.max_fn);
									break;
								case 1:
									a = t.min_fn == Track::MIN_CONTENT;
									p = max_fn_intrinsic(t.max_fn);
									break;
								case 2:
									a = t.min_fn == Track::MAX_CONTENT;
									p = max_fn_maxc(t.max_fn);
									break;
								case 3:
									a = max_fn_intrinsic(t.max_fn);
									break;
								case 4:
									a = max_fn_maxc(t.max_fn);
									break;
							}
						}
						affected.push_back(a);
						prefer.push_back(p);
					}
					const int kind = pass == 0 ? 2 : (pass == 1 || pass == 3 ? 0 : 1);
					const float contrib = contribution(it, p_ax, kind);
					LocalVector<float> incurred;
					incurred.resize(end - first);
					for (uint32_t q = 0; q < incurred.size(); q++) {
						incurred[q] = 0.0f;
					}
					distribute(p_ax, first, end, contrib, affected, prefer, false, pass >= 3, incurred);
					for (int i = first; i < end; i++) {
						planned[i] = MAX(planned[i], incurred[i - first]);
					}
				}
				for (int i = 0; i < n; i++) {
					if (planned[i] <= 0.0f) {
						continue;
					}
					if (pass < 3) {
						T[i].base += planned[i];
					} else if (Math::is_inf(T[i].limit)) {
						T[i].limit = T[i].base + planned[i];
					} else {
						T[i].limit += planned[i];
					}
				}
				if (pass == 2) {
					for (Track &t : T) {
						if (t.limit < t.base) {
							t.limit = t.base;
						}
					}
				}
			}
		}
		gi = gend;
	}

	// 11.5 step 4: items spanning flexible tracks, together, distributing to the flexible tracks only.
	{
		LocalVector<float> planned;
		planned.resize(n);
		for (int i = 0; i < n; i++) {
			planned[i] = 0.0f;
		}
		for (int bi : by_span) {
			GridItem &it = items[bi];
			if (it.span[p_ax] < 2 || !crosses_flex(it, p_ax)) {
				continue;
			}
			const int first = it.start[p_ax];
			const int end = it.end(p_ax);
			LocalVector<uint8_t> affected, prefer;
			for (int i = first; i < end; i++) {
				affected.push_back(T[i].is_flex() && !T[i].collapsed);
				prefer.push_back(1);
			}
			LocalVector<float> incurred;
			incurred.resize(end - first);
			for (uint32_t q = 0; q < incurred.size(); q++) {
				incurred[q] = 0.0f;
			}
			distribute(p_ax, first, end, contribution(it, p_ax, 0), affected, prefer, true, false, incurred);
			for (int i = first; i < end; i++) {
				planned[i] = MAX(planned[i], incurred[i - first]);
			}
		}
		for (int i = 0; i < n; i++) {
			T[i].base += planned[i];
		}
	}

	// Step 5: infinite growth limits become the base size.
	for (Track &t : T) {
		if (Math::is_inf(t.limit) || t.limit < t.base) {
			t.limit = t.base;
		}
		if (t.is_flex()) {
			t.limit = t.base;
		}
	}

	// 11.6 Maximise tracks.
	if (p_avail >= 0.0f) {
		float free = p_avail - tracks_total(p_ax);
		for (int guard = 0; guard <= n && free > 0.0001f; guard++) {
			int open = 0;
			for (const Track &t : T) {
				if (t.base < t.limit - 0.0001f) {
					open++;
				}
			}
			if (open == 0) {
				break;
			}
			const float share = free / open;
			float given = 0.0f;
			for (Track &t : T) {
				if (t.base < t.limit - 0.0001f) {
					const float add = MIN(share, t.limit - t.base);
					t.base += add;
					given += add;
				}
			}
			free -= given;
			if (given <= 0.0001f) {
				break;
			}
		}
	} else if (p_max_content) {
		for (Track &t : T) {
			t.base = t.limit;
		}
	}

	// 11.7 Expand flexible tracks.
	bool any_flex = false;
	for (const Track &t : T) {
		if (t.is_flex() && !t.collapsed) {
			any_flex = true;
		}
	}
	if (any_flex) {
		float fr = 0.0f;
		if (p_avail >= 0.0f) {
			fr = find_fr(p_ax, 0, n, p_avail);
		} else if (intrinsic && !p_max_content) {
			fr = 0.0f; // 11.7.1: under a min-content constraint the used flex fraction is zero, so `1fr 1fr` is as wide as the two items' own minimums, not twice the widest
		} else {
			fr = 0.0f;
			for (const Track &t : T) {
				if (t.is_flex() && !t.collapsed) {
					fr = MAX(fr, t.max_v > 1.0f ? t.base / t.max_v : t.base);
				}
			}
			for (int bi : by_span) {
				GridItem &it = items[bi];
				if (!crosses_flex(it, p_ax)) {
					continue;
				}
				const float contrib = contribution(it, p_ax, 1);
				fr = MAX(fr, find_fr(p_ax, it.start[p_ax], it.end(p_ax), contrib));
			}
			float total = 0.0f;
			for (const Track &t : T) {
				total += (t.is_flex() && !t.collapsed ? MAX(t.base, fr * t.max_v) : t.base) + t.gutter_after;
			}
			const float clamped = clamp_content(p_ax, total);
			if (clamped != total) {
				fr = find_fr(p_ax, 0, n, clamped);
			}
		}
		if (p_avail < 0.0f || !expand_flex_as_blink(T, p_avail, fr)) {
			for (Track &t : T) {
				if (t.is_flex() && !t.collapsed) {
					t.base = MAX(t.base, fr * t.max_v);
					t.limit = t.base;
				}
			}
		}
	}
	for (Track &t : T) {
		t.base = snap(t.base);
	}
}

// 11.8 Stretch auto tracks, once the container's size in the axis is final.
void GridLayout::stretch_auto_tracks(int p_ax, float p_final_avail) {
	const AlignValue &cv = p_ax == 0 ? style.justify_content : style.align_content;
	if (cv.value != ALIGN_NORMAL && cv.value != ALIGN_STRETCH && cv.value != ALIGN_AUTO) {
		return;
	}
	LocalVector<Track> &T = tracks[p_ax];
	const float free = p_final_avail - tracks_total(p_ax);
	if (free <= 0.0001f) {
		return;
	}
	int autos = 0;
	for (const Track &t : T) {
		if (t.max_fn == Track::AUTO && !t.collapsed) {
			autos++;
		}
	}
	if (autos == 0) {
		return;
	}
	float rem = free;
	for (Track &t : T) {
		if (t.max_fn == Track::AUTO && !t.collapsed) {
			const float share = snap(rem / autos);
			t.base += share;
			rem -= share;
			autos--;
		}
	}
}

// justify-content / align-content: where the tracks start and how much space goes between them (CSS Grid 10.5).
void GridLayout::position_tracks(int p_ax, float p_inner) {
	LocalVector<Track> &T = tracks[p_ax];
	const int n = (int)T.size();
	if (sub_axis[p_ax]) {
		// A subgrid's tracks are its parent's: they start where the parent's line is, which is outside the content box by the edges.
		float p = -import_[p_ax].edge_start;
		for (int i = 0; i < n; i++) {
			T[i].size = T[i].base;
			T[i].pos = snap(p);
			p += T[i].size + T[i].gutter_after;
		}
		return;
	}
	float total = 0.0f;
	int live = 0;
	for (Track &t : T) {
		t.size = t.base;
		total += t.size + t.gutter_after;
		if (!t.collapsed) {
			live++;
		}
	}
	const AlignValue &cv = p_ax == 0 ? style.justify_content : style.align_content;
	Alignment a = cv.value;
	if (a == ALIGN_LEFT) {
		a = rtl ? ALIGN_END : ALIGN_START;
	} else if (a == ALIGN_RIGHT) {
		a = rtl ? ALIGN_START : ALIGN_END;
	}
	const float free = p_inner - total;
	float lead = 0.0f;
	float between = 0.0f;
	switch (a) {
		case ALIGN_SPACE_BETWEEN:
			if (free > 0.0f && live > 1) {
				between = free / (live - 1);
			}
			break;
		case ALIGN_SPACE_AROUND:
			if (free > 0.0f && live > 0) {
				between = free / live;
				lead = between / 2.0f;
			} else {
				lead = free / 2.0f;
			}
			break;
		case ALIGN_SPACE_EVENLY:
			if (free > 0.0f && live > 0) {
				between = free / (live + 1);
				lead = between;
			} else {
				lead = free / 2.0f;
			}
			break;
		case ALIGN_NORMAL:
		case ALIGN_STRETCH:
		case ALIGN_AUTO:
			break;
		default: {
			AxisInfo info;
			info.horizontal = p_ax == 0;
			AxisPos pos = map_alignment(a, info);
			if (cv.safe && free < 0.0f) {
				pos = POS_START;
			}
			if (pos == POS_END) {
				lead = free;
			} else if (pos == POS_CENTER) {
				lead = free / 2.0f;
			}
			break;
		}
	}
	float p = lead;
	int seen = 0;
	for (int i = 0; i < n; i++) {
		T[i].pos = snap(p);
		p += T[i].size + T[i].gutter_after;
		if (!T[i].collapsed) {
			seen++;
			if (seen < live) {
				p += between;
			}
		}
	}
}

// ---------------------------------------------------------------- Output

Rect2 GridLayout::item_area(const GridItem &p_it, const Vector2 &p_content_origin) const {
	float lo[2], sz[2];
	for (int ax = 0; ax < 2; ax++) {
		const Track &a = tracks[ax][p_it.start[ax]];
		const Track &b = tracks[ax][p_it.end(ax) - 1];
		lo[ax] = a.pos;
		sz[ax] = b.pos + b.size - a.pos;
	}
	float x = lo[0];
	if (rtl) {
		x = content_size[0] - (lo[0] + sz[0]);
	}
	return Rect2(p_content_origin + Vector2(x, lo[1]), Vector2(sz[0], sz[1]));
}

// The logical position of a grid line used as a start edge (the start of the track after it) or an end edge (the end of the
// track before it); -INF/INF-free: callers check that the line exists.
float GridLayout::line_edge(int p_ax, int p_line, bool p_as_start) const {
	const LocalVector<Track> &T = tracks[p_ax];
	const int n = (int)T.size();
	if (p_as_start) {
		if (p_line >= n) {
			return T[n - 1].pos + T[n - 1].size;
		}
		return T[p_line].pos;
	}
	if (p_line <= 0) {
		return T[0].pos;
	}
	return T[p_line - 1].pos + T[p_line - 1].size;
}

// CSS Grid 9: the containing block of an out-of-flow child is its grid area when the grid container is its containing
// block; its static position is that of a sole grid item in the container's content box (CSS Grid 9.2).
void GridLayout::place_out_of_flow(const Vector2 &p_content_origin) {
	const Box &self = e.box(id);
	const Vector2 padding_origin = self.border_rect.position + Vector2(self.border.left, self.border.top);
	const Vector2 padding_size = Vector2(cs.content_w + self.padding.left + self.padding.right, (content_size[1] >= 0.0f ? content_size[1] : 0.0f) + self.padding.top + self.padding.bottom);
	for (BoxId c : out_of_flow) {
		Box &b = e.box(c);
		const ComputedStyle &s = *b.style;
		// Static position rectangle and alignment.
		{
			const bool replaced_like = b.type == BOX_REPLACED;
			(void)replaced_like;
			uint8_t al[2] = { 0, 0 };
			for (int ax = 0; ax < 2; ax++) {
				const AlignValue &v = ax == 0 ? (s.justify_self.value == ALIGN_AUTO ? style.justify_items : s.justify_self) : (s.align_self.value == ALIGN_AUTO ? style.align_items : s.align_self);
				Alignment a = v.value;
				if (a == ALIGN_LEFT) {
					a = rtl ? ALIGN_END : ALIGN_START;
				} else if (a == ALIGN_RIGHT) {
					a = rtl ? ALIGN_START : ALIGN_END;
				}
				AxisInfo info;
				info.horizontal = ax == 0;
				const AxisPos pos = map_alignment(a, info);
				uint8_t phys = pos == POS_CENTER ? 1 : (pos == POS_END ? 2 : 0);
				if (ax == 0 && rtl && phys != 1) {
					phys = 2 - phys;
				}
				al[ax] = phys;
			}
			b.has_static_area = true;
			b.rare_mut().static_area = Rect2(p_content_origin, Vector2(cs.content_w, content_size[1] >= 0.0f ? content_size[1] : 0.0f));
			b.rare_mut().static_align_x = al[0];
			b.rare_mut().static_align_y = al[1];
			b.border_rect.position = p_content_origin;
		}
		if (b.containing_block != id) {
			continue;
		}
		const GridLine *starts[2] = { &s.grid_column_start, &s.grid_row_start };
		const GridLine *ends[2] = { &s.grid_column_end, &s.grid_row_end };
		bool any = false;
		float lo[2] = { (float)padding_origin.x, (float)padding_origin.y };
		float hi[2] = { (float)(padding_origin.x + padding_size.x), (float)(padding_origin.y + padding_size.y) };
		for (int ax = 0; ax < 2; ax++) {
			float edge[2] = { NAN, NAN }; // logical start / end positions in the content box
			for (int side = 0; side < 2; side++) {
				const GridLine &gl = side == 0 ? *starts[ax] : *ends[ax];
				if (gl.kind == GridLine::AUTO || gl.kind == GridLine::SPAN) {
					continue;
				}
				const Edge ed = edge_of(gl, side == 0, ax);
				const int line = ed.line + offset[ax];
				if (ed.kind != Edge::LINE || line < 0 || line > (int)tracks[ax].size() || tracks[ax].is_empty()) {
					continue; // A line that does not exist counts as auto.
				}
				edge[side] = line_edge(ax, line, side == 0);
			}
			for (int side = 0; side < 2; side++) {
				if (Math::is_nan(edge[side])) {
					continue;
				}
				any = true;
				float phys = 0.0f;
				const float origin = ax == 0 ? p_content_origin.x : p_content_origin.y;
				if (ax == 0 && rtl) {
					phys = origin + cs.content_w - edge[side];
				} else {
					phys = origin + edge[side];
				}
				const bool is_low = (ax == 0 && rtl) ? side == 1 : side == 0;
				if (is_low) {
					lo[ax] = phys;
				} else {
					hi[ax] = phys;
				}
			}
		}
		if (any) {
			b.has_abspos_cb = true;
			b.rare_mut().abspos_cb = Rect2(Vector2(lo[0], lo[1]), Vector2(MAX(0.0f, hi[0] - lo[0]), MAX(0.0f, hi[1] - lo[1])));
		}
	}
}

void GridLayout::set_baselines() {
	Box &self = e.box(id);
	self.first_baseline = NAN;
	self.last_baseline = NAN;
	if (items.is_empty()) {
		return;
	}
	auto baseline_of = [&](const GridItem &p_it, bool p_last) {
		const Box &b = e.box(p_it.id);
		float v = p_last ? b.last_baseline : b.first_baseline;
		if (Math::is_nan(v)) {
			v = p_last ? b.first_baseline : b.last_baseline;
		}
		if (Math::is_nan(v)) {
			v = b.border_rect.position.y + b.border_rect.size.y;
		}
		return v;
	};
	int first_row = INT32_MAX;
	int last_row = -1;
	for (const GridItem &it : items) {
		first_row = MIN(first_row, it.start[1]);
		last_row = MAX(last_row, it.end(1) - 1);
	}
	int pick = -1;
	for (int i = 0; i < (int)items.size(); i++) {
		if (items[i].start[1] == first_row) {
			if (pick < 0) {
				pick = i;
			}
			if (items[i].align[1] == POS_BASELINE) {
				pick = i;
				break;
			}
		}
	}
	self.first_baseline = baseline_of(items[pick], false);
	pick = -1;
	for (int i = (int)items.size() - 1; i >= 0; i--) {
		if (items[i].end(1) - 1 == last_row) {
			if (pick < 0) {
				pick = i;
			}
			if (items[i].align[1] == POS_LAST_BASELINE) {
				pick = i;
				break;
			}
		}
	}
	self.last_baseline = baseline_of(items[pick], true);
}

void GridLayout::record_used_tracks() {
	Box &self = e.box(id);
	for (int ax = 0; ax < 2; ax++) {
		GridUsedAxis &u = self.rare_mut().grid_used[ax];
		const GridTrackList &list = ax == 0 ? style.grid().grid_template_columns : style.grid().grid_template_rows;
		if (list.masonry || (list.subgrid && !sub_axis[ax]) || tracks[ax].is_empty()) {
			u.valid = false;
			continue;
		}
		u.valid = true;
		u.subgrid = list.subgrid;
		const int n = (int)tracks[ax].size();
		u.sizes.resize(n);
		for (int i = 0; i < n; i++) {
			u.sizes.set(i, tracks[ax][i].size);
		}
		// The names of the lines the template gives (the subgrid's own, not the ones it takes from its parent).
		bool any = false;
		Vector<String> names;
		names.resize(n + 1);
		for (int i = 0; i <= n; i++) {
			Vector<StringName> line;
			if (u.subgrid) {
				if (i < list.tracks.size()) {
					line = list.tracks[i].line_names_before;
				} else if (!list.repeats.is_empty() && !list.repeats[0].tracks.is_empty()) {
					const GridRepeat &rep = list.repeats[0];
					line = rep.tracks[(i - list.tracks.size()) % rep.tracks.size()].line_names_before;
				}
			} else {
				const int j = i - offset[ax];
				if (j >= 0 && j < (int)exp[ax].lines.size()) {
					line = exp[ax].lines[j];
				}
			}
			String text;
			for (const StringName &nm : line) {
				text += (text.is_empty() ? "" : " ") + String(nm);
			}
			any = any || !text.is_empty();
			names.set(i, text);
		}
		u.names = any || u.subgrid ? names : Vector<String>();
	}
}

void GridLayout::run(const AvailableSpace &p_space, float p_cb_w, float p_cb_h) {
	cs = resolve_container_sizes(e, id, p_space, p_cb_w, p_cb_h, true);
	content_size[0] = cs.content_w;
	content_size[1] = cs.content_h;
	gap[0] = snap(resolve_px(style.column_gap, cs.content_w));
	// A percentage row gap against an indefinite height is 0 while sizing; Chrome then resolves it against the
	// resulting content height for placement (without growing the container).
	const bool pct_row_gap = cs.content_h < 0.0f && style.row_gap.kind == Length::FIXED && style.row_gap.percent != 0.0f;
	gap[1] = snap(resolve_px(style.row_gap, cs.content_h));
	// `grid-template-rows: masonry` (the draft's spelling), or display: grid-lanes with lanes that are columns (the default direction).
	// grid-lanes-direction: normal takes the direction from the templates: lanes that are rows when only grid-template-rows is given.
	const bool lanes_rows = style.display_grid_lanes && (style.grid().grid_lanes_direction == 1 || (style.grid().grid_lanes_direction == 0 && !style.grid().grid_template_rows.none && style.grid().grid_template_columns.none));
	const bool lanes = style.display_grid_lanes && !lanes_rows;
	if (lanes_rows) {
		if (e.box(id).has_rare()) {
			e.box(id).rare_mut().grid_used[0].valid = e.box(id).rare_mut().grid_used[1].valid = false;
		}
		run_masonry_rows(p_cb_h);
		return;
	}
	if (lanes || (style.grid().grid_template_rows.masonry && !style.grid().grid_template_columns.masonry)) {
		if (e.box(id).has_rare()) {
			e.box(id).rare_mut().grid_used[0].valid = e.box(id).rare_mut().grid_used[1].valid = false;
		}
		run_masonry(p_cb_h);
		return;
	}
	fetch_imports();
	prepare();

	const Box &self0 = e.box(id);
	const Vector2 origin = self0.border_rect.position;
	const Vector2 content_origin = origin + Vector2(self0.border.left + self0.padding.left, self0.border.top + self0.padding.top);

	// Columns.
	size_axis(0, cs.content_w, false);
	stretch_auto_tracks(0, cs.content_w);
	position_tracks(0, cs.content_w);

	// Item widths now that the columns are known; then the rows.
	for (GridItem &it : items) {
		const Rect2 area = item_area(it, content_origin);
		resolve_inline(it, area.size.x);
	}
	// A subgrid in the columns has them from here on, for measuring its height as well as for laying it out.
	LocalVector<Pair<int, BoxId>> registered;
	for (GridItem &it : items) {
		if (!it.sub[0]) {
			continue;
		}
		e.resolve_box_edges(it.id, cs.content_w >= 0.0f ? cs.content_w : 0.0f);
		SubgridImport imp;
		make_import(it, 0, false, imp);
		g_subgrid_imports[0][it.id] = imp;
		registered.push_back(Pair<int, BoxId>(0, it.id));
		Box &sbx = e.box(it.id);
		sbx.cache_cur.valid = false;
		if (sbx.has_cache_prev()) {
			sbx.cache_prev_mut().valid = false;
		}
		sbx.summary_state = false;
		sbx.hfw_valid = false;
	}
	// Baseline sharing groups in the block axis: items aligned by baseline in the same first row.
	{
		HashMap<int, float> asc, desc;
		for (GridItem &it : items) {
			if (it.align[1] != POS_BASELINE && it.align[1] != POS_LAST_BASELINE) {
				continue;
			}
			if (it.am[0] || it.am[2]) {
				it.align[1] = POS_START;
				continue;
			}
			measure_content_height(it);
			const int row = it.start[1];
			if (it.align[1] == POS_BASELINE) {
				const float a = it.m[0] + it.off_first;
				HashMap<int, float>::Iterator f = asc.find(row);
				asc[row] = f ? MAX(f->value, a) : a;
			} else {
				const float d = it.m[2] + (it.content_h - it.off_last);
				HashMap<int, float>::Iterator f = desc.find(row);
				desc[row] = f ? MAX(f->value, d) : d;
			}
		}
		for (GridItem &it : items) {
			const int row = it.start[1];
			if (it.align[1] == POS_BASELINE) {
				it.shim_top = snap(asc[row] - (it.m[0] + it.off_first));
			} else if (it.align[1] == POS_LAST_BASELINE) {
				it.shim_bottom = snap(desc[row] - (it.m[2] + (it.content_h - it.off_last)));
			}
		}
	}
	size_axis(1, cs.content_h, true);
	float inner_h = 0.0f;
	if (cs.content_h >= 0.0f) {
		inner_h = cs.content_h;
	} else {
		float total = 0.0f;
		for (const Track &t : tracks[1]) {
			total += t.base + t.gutter_after;
		}
		inner_h = snap(clamp_content(1, total));
	}
	content_size[1] = inner_h;
	if (pct_row_gap) {
		gap[1] = snap(resolve_px(style.row_gap, inner_h));
		compute_gutters(1);
	}
	stretch_auto_tracks(1, inner_h);
	position_tracks(1, inner_h);

	// Final geometry of the items.
	for (GridItem &it : items) {
		const Rect2 area = item_area(it, content_origin);
		resolve_block(it, area.size.y);
		const float used_w = it.used_w;
		const float used_h = it.used_h;
		// A subgrid in the rows has them now (the columns it has had since they were sized).
		if (it.sub[1]) {
			e.resolve_box_edges(it.id, cs.content_w >= 0.0f ? cs.content_w : 0.0f);
			SubgridImport imp;
			make_import(it, 1, false, imp);
			g_subgrid_imports[1][it.id] = imp;
			registered.push_back(Pair<int, BoxId>(1, it.id));
		}
		if (it.sub[0] || it.sub[1]) {
			Box &sbx = e.box(it.id);
			sbx.cache_cur.valid = false; // what it lays out depends on the tracks, which its cache key does not hold
			if (sbx.has_cache_prev()) {
				sbx.cache_prev_mut().valid = false;
			}
			sbx.summary_state = false;
			sbx.hfw_valid = false;
		}
		layout_forced(e, it.id, used_w, used_h, area.size.x, area.size.y);
		const float x = area.position.x + it.x_off;
		place_box(e, it.id, Vector2(x, area.position.y + it.y_off));
	}

	for (const Pair<int, BoxId> &r : registered) {
		g_subgrid_imports[r.first].erase(r.second);
	}

	// Size containment: the content does not make the box taller (min-height and max-height still apply).
	const bool size_contained = (e.size_axes(id) & CONTAINER_AXIS_BLOCK) != 0;
	e.box(id).border_rect.size = Vector2(cs.width, cs.height >= 0.0f ? cs.height : (size_contained ? snap(e.clamp_height(id, cs.pbv + e.contain_intrinsic(id, false), p_cb_h)) : snap(container_auto_height(e, id, inner_h + cs.pbv, cs.pbv, p_cb_h))));
	place_out_of_flow(content_origin);
	set_baselines();
	record_used_tracks();
}

// CSS Grid 3: `grid-template-rows: masonry`. The columns are an ordinary grid axis; in the other axis the items are not in rows but
// stacked down the columns: each goes to the column (or the run of columns it spans) where it ends up highest, within a tolerance of
// 1em of the best (the draft's initial item-tolerance, so a tie goes to the earlier column), and the next in that column starts under
// it. An item with a column of its own (grid-column) goes there, in its turn (items are placed in order, as Chrome's flagged
// display: grid-lanes does). The container is as tall as the tallest column. `grid-template-columns:
// masonry` (the other direction) is not laid out: it behaves as `none`.
void GridLayout::run_masonry(float p_cb_h) {
	rtl = style.direction == DIRECTION_RTL;
	exp[0] = Expanded();
	exp[1] = Expanded();
	expand_template(style.grid().grid_template_columns, content_size[0], gap[0], exp[0]);
	explicit_count[0] = (int)exp[0].tracks.size();
	explicit_count[1] = 0;
	build_names();
	collect_items();
	// Where each item goes in the column axis: its grid-column when it has one, else a place for sizing the columns (they take
	// turns) that the packing below replaces.
	int min_start = 0;
	for (GridItem &it : items) {
		const ComputedStyle &s = *e.box(it.id).style;
		resolve_axis(edge_of(s.grid_column_start, true, 0), edge_of(s.grid_column_end, false, 0), 0, it.def[0], it.start[0], it.span[0]);
		it.def[1] = true;
		it.start[1] = 0;
		it.span[1] = 1;
		it.placed = true;
		if (it.def[0]) {
			min_start = MIN(min_start, it.start[0]);
		}
	}
	offset[0] = -min_start;
	offset[1] = 0;
	count[0] = explicit_count[0] + offset[0];
	count[1] = 1;
	for (GridItem &it : items) {
		if (it.def[0]) {
			it.start[0] += offset[0];
			count[0] = MAX(count[0], it.end(0));
		} else {
			count[0] = MAX(count[0], it.span[0]);
		}
	}
	count[0] = MAX(count[0], 1);
	int turn = 0;
	for (GridItem &it : items) {
		if (!it.def[0]) {
			it.span[0] = MIN(it.span[0], count[0]);
			it.start[0] = turn % MAX(1, count[0] - it.span[0] + 1);
			turn++;
		}
	}
	build_tracks(0);
	build_tracks(1);
	const Box &self0 = e.box(id);
	const Vector2 origin = self0.border_rect.position;
	const Vector2 content_origin = origin + Vector2(self0.border.left + self0.padding.left, self0.border.top + self0.padding.top);
	size_axis(0, cs.content_w, false);
	stretch_auto_tracks(0, cs.content_w);
	position_tracks(0, cs.content_w);

	LocalVector<float> running;
	for (int i = 0; i < count[0]; i++) {
		running.push_back(0.0f);
	}
	LocalVector<int> order;
	for (int i = 0; i < (int)items.size(); i++) {
		order.push_back(i);
	}
	// A percentage is of the content box in the grid axis (the width, for lanes that are columns), `infinite` is a tolerance nothing is outside of.
	const float tolerance = style.grid().flow_tolerance.kind == Length::FIXED ? MAX(0.0f, resolve_px(style.grid().flow_tolerance, cs.content_w >= 0.0f ? cs.content_w : 0.0f)) : style.font_size;
	LocalVector<float> top;
	top.resize(items.size());
	float tallest = 0.0f;
	bool any = false;
	int prev_lane = -1; // the column the previous item went to
	for (int idx : order) {
		GridItem &it = items[idx];
		it.align[1] = POS_START; // nothing to stretch to: the item is as tall as its content
		if (!it.def[0]) {
			// The column where the item would start highest, or one within the tolerance of it: of those the first after the column the
			// previous item went to (as Chrome's flagged display: grid-lanes does), the first of all for the first item.
			float best = INF;
			for (int c = 0; c + it.span[0] <= count[0]; c++) {
				float at = 0.0f;
				for (int k = c; k < c + it.span[0]; k++) {
					at = MAX(at, running[k]);
				}
				best = MIN(best, at);
			}
			int chosen = 0;
			const int lanes_n = MAX(1, count[0]);
			for (int o = 1; o <= lanes_n; o++) {
				const int c = (prev_lane + o) % lanes_n;
				if (c + it.span[0] > count[0]) {
					continue;
				}
				float at = 0.0f;
				for (int k = c; k < c + it.span[0]; k++) {
					at = MAX(at, running[k]);
				}
				if (at <= best + tolerance + 0.001f) {
					chosen = c;
					break;
				}
			}
			it.start[0] = chosen;
		}
		const Rect2 area = item_area(it, content_origin);
		resolve_inline(it, area.size.x);
		it.content_h = -1.0f;
		resolve_block(it, 0.0f);
		float at = 0.0f;
		for (int k = it.start[0]; k < it.end(0); k++) {
			at = MAX(at, running[k]);
		}
		top[idx] = at;
		prev_lane = it.start[0];
		const float outer = it.m[0] + it.used_h + it.m[2];
		for (int k = it.start[0]; k < it.end(0); k++) {
			running[k] = at + outer + gap[1];
		}
		tallest = MAX(tallest, at + outer);
		any = true;
	}
	(void)any;
	const float inner_h = cs.content_h >= 0.0f ? cs.content_h : snap(clamp_content(1, tallest));
	content_size[1] = inner_h;
	tracks[1][0].size = inner_h;
	tracks[1][0].pos = 0.0f;
	for (int i = 0; i < (int)items.size(); i++) {
		GridItem &it = items[i];
		const Rect2 area = item_area(it, content_origin);
		layout_forced(e, it.id, it.used_w, it.used_h, area.size.x, it.used_h + it.m[0] + it.m[2]);
		place_box(e, it.id, Vector2(area.position.x + it.x_off, content_origin.y + top[i] + it.y_off));
	}
	const bool size_contained = (e.size_axes(id) & CONTAINER_AXIS_BLOCK) != 0;
	e.box(id).border_rect.size = Vector2(cs.width, cs.height >= 0.0f ? cs.height : (size_contained ? snap(e.clamp_height(id, cs.pbv + e.contain_intrinsic(id, false), p_cb_h)) : snap(container_auto_height(e, id, inner_h + cs.pbv, cs.pbv, p_cb_h))));
	place_out_of_flow(content_origin);
	set_baselines();
}

// CSS Grid 3: `display: grid-lanes; grid-lanes-direction: row`, the masonry of rows. The lanes are the rows (grid-template-rows) and the
// items are dealt out along them, each as wide as its content (a width it has, else max-content: it does not wrap) and as tall as
// its lane (stretched), to the lane where it starts earliest (within the tolerance of the best, the first after the lane the previous
// item went to), the next in a lane starting after it and the gap. The columns are not a grid axis: the container's width does not
// limit where the items go, they run on past it. Chrome 159 (display: grid-lanes behind its flag) is the reference.
void GridLayout::run_masonry_rows(float p_cb_h) {
	rtl = style.direction == DIRECTION_RTL;
	exp[0] = Expanded();
	exp[1] = Expanded();
	expand_template(style.grid().grid_template_rows, content_size[1], gap[1], exp[1]);
	explicit_count[0] = 0;
	explicit_count[1] = (int)exp[1].tracks.size();
	build_names();
	collect_items();
	int min_start = 0;
	for (GridItem &it : items) {
		const ComputedStyle &s = *e.box(it.id).style;
		resolve_axis(edge_of(s.grid_row_start, true, 1), edge_of(s.grid_row_end, false, 1), 1, it.def[1], it.start[1], it.span[1]);
		it.def[0] = true;
		it.start[0] = 0;
		it.span[0] = 1;
		it.placed = true;
		if (it.def[1]) {
			min_start = MIN(min_start, it.start[1]);
		}
	}
	offset[0] = 0;
	offset[1] = -min_start;
	count[0] = 1;
	count[1] = explicit_count[1] + offset[1];
	for (GridItem &it : items) {
		if (it.def[1]) {
			it.start[1] += offset[1];
			count[1] = MAX(count[1], it.end(1));
		} else {
			count[1] = MAX(count[1], it.span[1]);
		}
	}
	count[1] = MAX(count[1], 1);
	int turn = 0;
	for (GridItem &it : items) {
		if (!it.def[1]) {
			it.span[1] = MIN(it.span[1], count[1]);
			it.start[1] = turn % MAX(1, count[1] - it.span[1] + 1);
			turn++;
		}
	}
	build_tracks(0);
	build_tracks(1);
	const Box &self0 = e.box(id);
	const Vector2 content_origin = self0.border_rect.position + Vector2(self0.border.left + self0.padding.left, self0.border.top + self0.padding.top);
	// The column axis is one track as wide as nothing limits: item widths are what they are.
	const float flow_avail = 1.0e7f;
	tracks[0][0].size = flow_avail;
	tracks[0][0].pos = 0.0f;
	for (GridItem &it : items) {
		it.align[0] = POS_START;
		resolve_inline(it, flow_avail);
	}

	LocalVector<float> running;
	for (int i = 0; i < count[1]; i++) {
		running.push_back(0.0f);
	}
	// A percentage is of the content box in the grid axis (the height, for lanes that are rows).
	const float tolerance = style.grid().flow_tolerance.kind == Length::FIXED ? MAX(0.0f, resolve_px(style.grid().flow_tolerance, cs.content_h >= 0.0f ? cs.content_h : 0.0f)) : style.font_size;
	LocalVector<float> left;
	left.resize(items.size());
	int prev_lane = -1;
	for (int idx = 0; idx < (int)items.size(); idx++) {
		GridItem &it = items[idx];
		if (!it.def[1]) {
			float best = INF;
			for (int c = 0; c + it.span[1] <= count[1]; c++) {
				float at = 0.0f;
				for (int k = c; k < c + it.span[1]; k++) {
					at = MAX(at, running[k]);
				}
				best = MIN(best, at);
			}
			int chosen = 0;
			const int lanes_n = MAX(1, count[1]);
			for (int o = 1; o <= lanes_n; o++) {
				const int c = (prev_lane + o) % lanes_n;
				if (c + it.span[1] > count[1]) {
					continue;
				}
				float at = 0.0f;
				for (int k = c; k < c + it.span[1]; k++) {
					at = MAX(at, running[k]);
				}
				if (at <= best + tolerance + 0.001f) {
					chosen = c;
					break;
				}
			}
			it.start[1] = chosen;
		}
		float at = 0.0f;
		for (int k = it.start[1]; k < it.end(1); k++) {
			at = MAX(at, running[k]);
		}
		left[idx] = at;
		prev_lane = it.start[1];
		const float outer = it.m[3] + it.used_w + it.m[1];
		for (int k = it.start[1]; k < it.end(1); k++) {
			running[k] = at + outer + gap[0];
		}
	}

	// The lanes (rows) are sized by what is in them, as the rows of a grid are.
	size_axis(1, cs.content_h, true);
	float inner_h = 0.0f;
	if (cs.content_h >= 0.0f) {
		inner_h = cs.content_h;
	} else {
		float total = 0.0f;
		for (const Track &t : tracks[1]) {
			total += t.base + t.gutter_after;
		}
		inner_h = snap(clamp_content(1, total));
	}
	content_size[1] = inner_h;
	stretch_auto_tracks(1, inner_h);
	position_tracks(1, inner_h);

	for (int i = 0; i < (int)items.size(); i++) {
		GridItem &it = items[i];
		const Rect2 area = item_area(it, content_origin);
		resolve_block(it, area.size.y);
		const float outer = it.m[3] + it.used_w + it.m[1];
		layout_forced(e, it.id, it.used_w, it.used_h, outer, area.size.y);
		// Right-to-left lanes start at the right edge.
		const float x = rtl ? content_origin.x + cs.content_w - left[i] - outer + it.m[3] : content_origin.x + left[i] + it.m[3];
		place_box(e, it.id, Vector2(x, area.position.y + it.y_off));
	}
	const bool size_contained = (e.size_axes(id) & CONTAINER_AXIS_BLOCK) != 0;
	e.box(id).border_rect.size = Vector2(cs.width, cs.height >= 0.0f ? cs.height : (size_contained ? snap(e.clamp_height(id, cs.pbv + e.contain_intrinsic(id, false), p_cb_h)) : snap(container_auto_height(e, id, inner_h + cs.pbv, cs.pbv, p_cb_h))));
	place_out_of_flow(content_origin);
	set_baselines();
}

float GridLayout::intrinsic_width(bool p_max, float *r_other) {
	intrinsic = true;
	const ComputedStyle &s = style;
	cs.pbh = style_pb(s, true);
	cs.pbv = style_pb(s, false);
	cs.content_w = -1.0f;
	cs.content_h = -1.0f;
	content_size[0] = -1.0f;
	content_size[1] = -1.0f;
	gap[0] = snap(resolve_px(s.column_gap, -1.0f));
	gap[1] = snap(resolve_px(s.row_gap, -1.0f));
	fetch_imports();
	prepare();
	for (GridItem &it : items) {
		e.resolve_box_edges(it.id, 0.0f);
		const Box &b = e.box(it.id);
		it.m[0] = b.margin.top;
		it.m[1] = b.margin.right;
		it.m[2] = b.margin.bottom;
		it.m[3] = b.margin.left;
		for (int i = 0; i < 4; i++) {
			if (it.am[i]) {
				it.m[i] = 0.0f;
			}
		}
	}
	size_axis(0, -1.0f, p_max);
	float total = 0.0f;
	for (const Track &t : tracks[0]) {
		total += t.base + t.gutter_after;
	}
	const float result = snap(total + cs.pbh);
	if (r_other) {
		// The other width from the same set-up (task 704): the tracks are sized again, the template and the placement are not made again.
		size_axis(0, -1.0f, !p_max);
		float other_total = 0.0f;
		for (const Track &t : tracks[0]) {
			other_total += t.base + t.gutter_after;
		}
		*r_other = snap(other_total + cs.pbh);
	}
	return result;
}

} // namespace

void LayoutEngine::layout_grid_container(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	GridLayout layout(*this, p_box);
	layout.run(p_space, p_cb_width, p_cb_height);
}

float LayoutEngine::grid_intrinsic_width(BoxId p_box, bool p_max, float *r_other) {
	if (size_axes(p_box) & CONTAINER_AXIS_INLINE) {
		return FlexGrid::snap(FlexGrid::style_pb(*box(p_box).style, true) + contain_intrinsic(p_box, true)); // Inline-size containment: no content size, contain-intrinsic-size instead.
	}
	GridLayout layout(*this, p_box);
	return layout.intrinsic_width(p_max, r_other);
}

} // namespace HtmlUI
