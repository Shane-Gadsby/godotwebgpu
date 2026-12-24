/**************************************************************************/
/*  layout_internal.h                                                     */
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

#include "css_counters.h"
#include "layout_frame.h"
#include "layout_tree.h"

#include "core/math/math_funcs.h"
#include "scene/resources/font.h"

// Internal declarations shared by the flow work package's layout files (box_tree.cpp, layout_engine.cpp, block_layout.cpp,
// inline_layout.cpp, positioned_layout.cpp). Not a contract header: nothing outside layout/ includes it.
//
// Conventions (see also layout_tree.h):
// - layout_box() lays a box out with its border box's top-left at (0, 0); descendants are in the same frame, and the
//   caller then moves the box into place with move_box(). Every layout function therefore starts by resetting
//   border_rect.position to the origin.
// - Sizes are snapped to 1/64 px like Chrome's LayoutUnit where it matters.

namespace HtmlUI {

// 64-bit hash combining (cache keys: a collision would show the wrong text, so 32 bits are not enough).
_FORCE_INLINE_ uint64_t mix64(uint64_t p_hash, uint64_t p_value) {
	uint64_t h = (p_hash ^ p_value) * 0x9E3779B97F4A7C15ull;
	return h ^ (h >> 29);
}

_FORCE_INLINE_ float snap_lu(float p_v) {
	return Math::round(p_v * 64.0f) / 64.0f;
}
_FORCE_INLINE_ float floor_lu(float p_v) {
	return Math::floor(p_v * 64.0f) / 64.0f;
}
_FORCE_INLINE_ float ceil_lu(float p_v) {
	return Math::ceil(p_v * 64.0f - 0.01f) / 64.0f;
}

// Resolves a <length-percentage> (FIXED kind only; keywords give 0) against a basis; basis < 0 counts percentages as 0.
_FORCE_INLINE_ float resolve_len(const Length &p_len, float p_basis) {
	return p_len.kind == Length::FIXED ? p_len.resolve(p_basis) : 0.0f;
}

// CSS 2 section 8.3.1: a collapsing margin is the largest positive plus the most negative of the adjoining margins.
struct MarginStrut {
	float pos = 0.0f;
	float neg = 0.0f;
	void add(float p_margin) {
		if (p_margin >= 0.0f) {
			pos = MAX(pos, p_margin);
		} else {
			neg = MIN(neg, p_margin);
		}
	}
	void merge(const MarginStrut &p_other) {
		pos = MAX(pos, p_other.pos);
		neg = MIN(neg, p_other.neg);
	}
	float value() const { return pos + neg; }
};

// What a block box tells its parent about its margins.
struct BlockMargins {
	MarginStrut top; // the box's own top margin collapsed with its first in-flow child's, when they are adjoining
	MarginStrut bottom; // likewise at the bottom
	bool through = false; // top and bottom margins are adjoining (an empty box): they collapse together
};

// Font metrics the way Chrome rounds them: ascent and descent are whole pixels.
struct FontMetricsPx {
	float ascent = 0.0f;
	float descent = 0.0f;
	float ascent_exact = 0.0f; // before rounding
	float line_gap = 0.0f; // the font's hhea line gap at this size, rounded: what `line-height: normal` adds to the rounded ascent and descent
	int size = 16; // The integer size handed to the TextServer.
	Ref<Font> font;
};

// One word of ASCII letters and digits, or a number (1,234.5, 12:34, 50/100, 75%): no language breaks a line inside one, so the
// TextServer does not have to look for opportunities. No text with a space is one: the space's mark is used for its width.
bool is_single_plain_word(const String &p_text);
// Such words, each with at most one of . , : ! ? after it, with single spaces between them (Wave 12, Find 3/12 herbs): a line breaks after
// each space and nowhere else, in any language.
bool is_plain_words(const String &p_text);

// Measures the font a style resolves to (cached per family/weight/style/size). Shared by layout and the style engine's
// font metrics provider (ex, ch, cap, lh and line-height: normal).
FontMetricsPx measure_font_metrics(const ComputedStyle &p_style);
// The measurements that load a glyph at the measuring size (task 514), made when a style asks: ex, cap and ch units and
// vertical-align: middle, not with every font's first line of text.
float measure_x_height(const ComputedStyle &p_style);
float measure_cap_height(const ComputedStyle &p_style);
float measure_zero_advance(const ComputedStyle &p_style);
void clear_font_metrics_cache();
// Blink's em height of a face (SimpleFontData::NormalizedTypoAscentAndDescent): the share of the em above the baseline, from the font's OS/2
// typographic ascender and descender (the hhea ones without), for a text server font RID of p_font or its fallbacks. False when unknown.
bool font_em_split(const Ref<Font> &p_font, RID p_font_rid, float &r_ascent_fraction);

// How far the em boxes of the faces a run of text was shaped with reach above and below its baseline (Blink's ruby_utils.cc ComputeEmHeight()), in the
// frame's terms: `up` is the side the glyphs' tops point to unless p_flipped.
struct EmExtent {
	float up = 0.0f;
	float down = 0.0f;
};

// The em-unit numbers Blink sizes a text control from: the OS/2 xAvgCharWidth and the head table's xMax - xMin. False when the
// font's file cannot be read (the caller estimates). layout/font_control_metrics.cpp.
bool font_control_metrics(const Ref<Font> &p_font, float &r_avg_em, float &r_max_em);
float font_control_char_width(float p_avg_em, float p_font_size); // what a text field counts its `size` characters in
void clear_font_control_metrics_cache();

enum IntrinsicMode : uint8_t {
	INTRINSIC_MIN,
	INTRINSIC_MAX,
};

// CSS 2 section 9.5: the floats of one block formatting context, as margin boxes in the frame of the context's root box
// (its border box's top-left is the origin; layout_box() lays boxes out in such a frame, see the conventions above).
struct FloatContext {
	struct Rec {
		Rect2 rect; // margin box
		bool left = true;
	};
	LocalVector<Rec> floats;
	float last_top = -1e30f; // rule 5: a float's top is not above an earlier float's top

	// Narrows [r_left, r_right] by the floats that overlap the band [p_y0, p_y1).
	void bounds(float p_y0, float p_y1, float &r_left, float &r_right) const {
		if (p_y1 <= p_y0) {
			p_y1 = p_y0 + 0.001f;
		}
		for (const Rec &f : floats) {
			if (f.rect.size.x <= 0.0f || f.rect.size.y <= 0.0f || f.rect.position.y >= p_y1 || f.rect.position.y + f.rect.size.y <= p_y0) {
				continue;
			}
			if (f.left) {
				r_left = MAX(r_left, f.rect.position.x + f.rect.size.x);
			} else {
				r_right = MIN(r_right, f.rect.position.x);
			}
		}
	}
	// The smallest bottom edge, below p_y0, of a float that overlaps the band; INFINITY when none does.
	float next_bottom(float p_y0, float p_y1) const {
		if (p_y1 <= p_y0) {
			p_y1 = p_y0 + 0.001f;
		}
		float best = INFINITY;
		for (const Rec &f : floats) {
			if (f.rect.size.x <= 0.0f || f.rect.size.y <= 0.0f || f.rect.position.y >= p_y1 || f.rect.position.y + f.rect.size.y <= p_y0) {
				continue;
			}
			best = MIN(best, f.rect.position.y + f.rect.size.y);
		}
		return best;
	}
	// The top-left of a new float's margin box of size p_size between p_cb_left and p_cb_right, not above p_y_min
	// (CSS 2 section 9.5.1 rules 1-9, with the float moved down until it fits beside the earlier ones).
	Vector2 place(bool p_left, const Vector2 &p_size, float p_cb_left, float p_cb_right, float p_y_min) {
		float y = MAX(p_y_min, last_top);
		for (int guard = 0; guard < 1000; guard++) {
			float l = p_cb_left, r = p_cb_right;
			bounds(y, y + p_size.y, l, r);
			const bool intruded = l > p_cb_left || r < p_cb_right;
			if (!intruded || r - l >= p_size.x) {
				float x = p_left ? l : r - p_size.x;
				if (!intruded && p_size.x > p_cb_right - p_cb_left) {
					x = p_left ? p_cb_left : p_cb_right - p_size.x; // wider than the containing block: overflow to the end
				}
				return Vector2(x, y);
			}
			float nb = next_bottom(y, y + p_size.y);
			if (nb == INFINITY) {
				return Vector2(p_left ? l : r - p_size.x, y);
			}
			y = nb;
		}
		return Vector2(p_cb_left, y);
	}
	void add(bool p_left, const Rect2 &p_rect) {
		Rec r;
		r.rect = p_rect;
		r.left = p_left;
		floats.push_back(r);
		last_top = MAX(last_top, p_rect.position.y);
	}
	// The bottom edge of the lowest float on the sides p_clear (1 left, 2 right, 3 both) names; -INFINITY when none.
	float clear_bottom(uint8_t p_clear) const {
		float best = -INFINITY;
		for (const Rec &f : floats) {
			if ((f.left && (p_clear & 1)) || (!f.left && (p_clear & 2))) {
				best = MAX(best, f.rect.position.y + f.rect.size.y);
			}
		}
		return best;
	}
	float max_bottom() const {
		float best = -INFINITY;
		for (const Rec &f : floats) {
			best = MAX(best, f.rect.position.y + f.rect.size.y);
		}
		return best;
	}
};

class FlowCtx {
public:
	LayoutEngine &eng;
	LayoutTree &tree;
	const Dom &dom;
	const StyleResult &styles;
	int quote_depth = 0; // How deep in open-quotes the box tree being built is (open-quote and close-quote count it in document order)
	CounterScope counters; // The CSS counters in scope at the point of the document the box tree is being built.
	// Task 745: the counters at every element are kept while a page that has counters is built (LayoutTree::counter_states), so that a
	// subtree rebuilt alone starts where the document stood at it. counters_failed: a rebuild changed what the rest of the page sees of the
	// counters and something there would read it, or the counters at its start were not known: the page is laid out in full.
	bool record_counters = false;
	bool counters_failed = false;
	HashSet<NodeId> counters_rebuilt; // the elements built again by this pass (their states are the new ones)
	void counters_record(NodeId p_node, bool p_exit);
	// Whether the counters at p_node are among the ones that are kept (a page with no counters of its own keeps its lists' and what is in them).
	bool counters_listed(NodeId p_node);
	// Whether a rebuild of p_node starts from the counters kept at it (task 745): it is built where the document stood at it.
	bool counters_kept_for(NodeId p_node);
	// Puts the scope where the document stood at p_node, before it applied its own counter properties: what the build left for it, or for
	// an element that has no box yet (p_inserted) what the element before it left. False: not known.
	bool counters_seed(NodeId p_node, bool p_inserted);
	// A subtree that was built again leaves the counters as p_new_exit, where it left p_old_exit: if that is not what the rest of the page
	// saw, the states of the elements that see it are brought along, or (when one of them would read what changed) the layout fails.
	// The run of siblings that changed sits among the children of p_parent, after p_prev (INVALID_NODE: first), whose subtree is not part of it.
	// (Task 789: the readers of the counter after it are collected in counters_followers, to be built again; a change that something else
	// reads, or that a reset or a set stops, fails.)
	void counters_settle(NodeId p_parent, NodeId p_prev, const LocalVector<CounterScope::Instance> &p_old_exit, const LocalVector<CounterScope::Instance> &p_new_exit);
	LocalVector<NodeId> counters_followers; // the children of the changed run's parent that hold something that shows a counter that changed
	HashSet<NodeId> counters_followers_seen;
	// An element that goes (display: none) takes what it did to the counters with it.
	void counters_removed(NodeId p_node);
	// An element the DOM took away from p_parent (it followed p_prev, INVALID_NODE: it was first) takes what it did with it.
	void counters_gone(NodeId p_node, NodeId p_parent, NodeId p_prev);
	const ComputedStyle *shared_anonymous_parent = nullptr; // shared_anonymous_style()'s last parent style and display, and what it made
	Display shared_anonymous_display = DISPLAY_NONE;
	const ComputedStyle *shared_anonymous = nullptr;

	explicit FlowCtx(LayoutEngine &p_engine) :
			eng(p_engine), tree(p_engine.get_tree()), dom(p_engine.get_dom()), styles(p_engine.get_styles()) {}

	_FORCE_INLINE_ Box &b(BoxId p_id) { return tree.boxes[p_id]; }
	_FORCE_INLINE_ const ComputedStyle &st(BoxId p_id) { return *tree.boxes[p_id].style; }

	// ---- box_tree.cpp ----
	void build();
	// A text node's new text, when its line is the only one of its formatting context, holds nothing else and measures the same (a score, a
	// timer: most fonts' digits are all as wide): the glyphs are swapped in the line and no box moves. False: lay it out.
	bool patch_text(BoxId p_text);
	void rebuild_children(BoxId p_box); // Perf package: rebuilds the boxes below one element's box (incremental layout).
	// Perf package (board task 208): a child of an element's box rebuilt without its siblings. plan_child_rebuild() says whether
	// that gives the box tree a full rebuild of the owner would give (the child is a plain in-flow block-level box before and
	// after, and for a box that appears or goes away every other child is one too); rebuild_child() builds the new box (apart,
	// not yet in the owner's child list) and set_child_boxes() puts the new list of boxes in.
	enum ChildRebuild : uint8_t {
		CHILD_REBUILD_NO, // rebuild the owner
		CHILD_REBUILD_REPLACE, // the child has a box and gets another
		CHILD_REBUILD_REMOVE, // the child has a box and gets none (display: none)
		CHILD_REBUILD_INSERT, // the child has none and gets one
		CHILD_REBUILD_NOTHING, // it has none and gets none
		CHILD_REBUILD_KEEP, // the child has a box and keeps it: only its size, margin, padding, border width, gap or flex factor changed (task 696)
	};
	// p_child is INVALID_NODE when children went from the owner and none came (p_gone: the boxes of the ones that went, see find_gone_children());
	// with a p_child, p_gone are boxes taken out as well as the one that comes.
	// p_batch: p_child is one of several changed children of the owner (or children went too): a box that appears or goes away is taken without
	// looking at the order of the owner's boxes, which batch_shape_ok() checks once for the whole list, and the boxes of the children that went
	// do not stop a child from being replaced.
	ChildRebuild plan_child_rebuild(BoxId p_owner, NodeId p_child, bool p_allow_shape_change, int &r_index, const LocalVector<BoxId> *p_gone = nullptr, bool p_batch = false);
	// Whether the owner's boxes are what a full build makes of it once p_children (with the kinds plan_child_rebuild() gave them, in p_batch mode) and p_gone are
	// dealt with: every box that stays is a plain element box, in the DOM's order, and the owner keeps one in the flow when a box went.
	bool batch_shape_ok(BoxId p_owner, const LocalVector<NodeId> &p_children, const LocalVector<ChildRebuild> &p_kinds, const LocalVector<BoxId> &p_gone);
	// The owner's child boxes in the DOM's order of their elements: p_boxes_by_node gives the box a changed child now has (INVALID_BOX: none), every other box stays.
	void order_child_boxes(BoxId p_owner, const LocalVector<NodeId> &p_children, const LocalVector<BoxId> &p_new_boxes, LocalVector<BoxId> &r_out);
	ChildRebuild plan_children_gone(BoxId p_owner, const LocalVector<BoxId> &p_gone, int &r_index);
	void find_gone_children(BoxId p_owner, LocalVector<BoxId> &r_gone);
	bool can_keep_boxes(NodeId p_node); // see plan_child_rebuild(): CHILD_REBUILD_KEEP
	// Whether the counters are known at every element of the page and nothing in them counts down: a child of p_owner that comes, goes or changes
	// is built from the counters before it, and what follows it that shows them is built again (counters_settle()).
	bool counters_known_at(NodeId p_owner);
	bool renew_empty_child(BoxId p_owner, NodeId p_child, BoxId p_box);
	BoxId rebuild_child(BoxId p_owner, NodeId p_child, bool p_inserted = false);
	void get_child_boxes(BoxId p_owner, LocalVector<BoxId> &r_out);
	void set_child_boxes(BoxId p_owner, const LocalVector<BoxId> &p_children);
	ComputedStyle *make_anonymous_style(const ComputedStyle *p_parent, Display p_display);
	// The same, for a box that is given its style as it is: the anonymous boxes made one after another under one parent style share one
	// (the runs of a block of mixed children). Not for a style that is written to afterwards.
	const ComputedStyle *shared_anonymous_style(const ComputedStyle *p_parent, Display p_display);
	// ::first-line: the ::first-line styles that reach the first line of the inline formatting context root p_root, outermost block
	// first (a block's first line is the first line of the nested block its content starts with), each with the properties its rules declared.
	struct FirstLineSource {
		const ComputedStyle *style = nullptr;
		const LocalVector<uint16_t> *declared = nullptr;
	};
	void first_line_sources(BoxId p_root, LocalVector<FirstLineSource> &r_out);

	// ---- layout_engine.cpp ----
	void layout_everything(const Vector2 &p_viewport);
	bool build_for_measure(const Vector2 &p_viewport); // layout_everything() up to the frames: the boxes and nothing laid out (false: there are vertical flows)
	// The end of a page's layout, once its boxes are in the page's frame: overflow, scroll containers and the document's scroll size.
	void finish_page(uint8_t p_root_frame, const Vector2 &p_viewport_physical);
	// finish_page() after a layout that laid out only the regions p_tops (boxes that nothing outside them reads, in a page of one flow): the
	// overflow of the boxes inside them is settled again, then the boxes above them, up to where one's does not change.
	// p_soft: regions whose overflow was already settled when they were laid out (with what their ink and hit rectangles were before).
	struct SoftRegion {
		BoxId box;
		Rect2 ink;
		Rect2 hit_ink;
	};
	void finish_regions(const LocalVector<BoxId> &p_tops, uint8_t p_root_frame, const Vector2 &p_viewport_physical, const LocalVector<BoxId> *p_transformed = nullptr, const LocalVector<SoftRegion> *p_soft = nullptr);
	void settle_document_overflow(const Rect2 &p_ink, uint8_t p_root_frame, const Vector2 &p_viewport_physical);
	void layout_root(const Vector2 &p_viewport); // layout_everything() without the box tree build: the layout from the ICB down
	// The layout cache. cache_lookup() says whether the subtree below p_box is still what laying it out with these inputs would
	// give (CACHE_HIT), or at least what the box's other recent call gave, size and baselines (CACHE_SUMMARY, the geometry stays
	// for the next call); cache_apply() answers from the cache, cache_store() records the layout that just finished.
	enum CacheResult : uint8_t {
		CACHE_MISS,
		CACHE_HIT,
		CACHE_SUMMARY,
	};
	CacheResult cache_lookup(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height);
	void cache_store(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height, const BlockMargins *p_margins, bool p_float_dependent = false);
	void cache_apply(BoxId p_box, CacheResult p_result, BlockMargins *r_margins);
	void cache_invalidate(BoxId p_box);
	void settle_summaries(uint32_t p_from = 0);
	void shift_subtree(BoxId p_box, const Vector2 &p_delta, bool p_skip_foreign_positioned);
	float intrinsic_border_width(BoxId p_box, IntrinsicMode p_mode);
	float intrinsic_contribution(BoxId p_box, IntrinsicMode p_mode, float p_cb_width); // outer (with margins), for parents
	void resolve_edges(BoxId p_box, float p_cb_width);
	bool is_out_of_flow(BoxId p_box); // abs/fixed or an outside list marker
	bool is_outside_marker(BoxId p_box);
	bool is_float(BoxId p_box); // float: left/right and not positioned absolutely
	bool establishes_positioned_cb(BoxId p_box); // position != static or has a transform
	float used_aspect_ratio(BoxId p_box); // 0 = none; width / height of the box-sizing box
	FontMetricsPx font_metrics(const ComputedStyle &p_style);

	// ---- block_layout.cpp ----
	BlockMargins layout_block(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height);
	// Lays out the block-level children of p_box (content box at p_content_left/top in the box's own frame). Returns the
	// content height. p_top_adjoin / p_bottom_adjoin: whether the first/last child's margins may collapse through p_box.
	float layout_block_children(BoxId p_box, float p_content_left, float p_content_top, float p_content_width, float p_cb_height, bool p_top_adjoin, bool p_bottom_adjoin, BlockMargins &r_margins, bool &r_empty);
	// Multi-column layout (multicol_layout.cpp): lays out the content of a multicol container in columns, returns its height.
	float layout_multicol(BoxId p_box, float p_content_left, float p_content_top, float p_content_width, float p_cb_height, float p_max_content_h, bool &r_empty);
	// The plan a multicol container nested in another one is laid out in (McPlan), as a cache key: 0 when it has none that applies.
	uint32_t mc_plan_key(BoxId p_box);
	void layout_replaced_impl(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height);
	void place_outside_marker(BoxId p_marker, BoxId p_item);
	// Block-level child placement helper shared with the ICB: resolves auto margins and returns the child's x.
	float child_x_for(BoxId p_child, float p_content_left, float p_content_width);

	// ---- inline_layout.cpp ----
	void layout_inline(BoxId p_ifc_root, float p_content_width, float p_content_height = -1.0f); // the height: -1 = auto, for floats' percentages
	// Floats (block_layout.cpp). The frame of the box being laid out sits at eng.float_origin in the float context's frame;
	// p_cb_left/right and p_y_min are in the former. layout_float() lays a float out at its shrink-to-fit size and returns
	// its margin box size; place_laid_out_float() puts it beside the earlier floats, no higher than p_y_min.
	Vector2 layout_float(BoxId p_float, float p_cb_width, float p_cb_height);
	void place_laid_out_float(BoxId p_float, const Vector2 &p_outer, float p_cb_left, float p_cb_right, float p_y_min);
	void place_float(BoxId p_float, float p_cb_left, float p_cb_right, float p_y_min, float p_cb_width, float p_cb_height) {
		place_laid_out_float(p_float, layout_float(p_float, p_cb_width, p_cb_height), p_cb_left, p_cb_right, p_y_min);
	}
	void inline_intrinsic(BoxId p_ifc_root, float &r_min, float &r_max);
	void free_ifc_results(BoxId p_ifc_root);

	// ---- table_layout.cpp ----
	bool is_table_box(BoxId p_box); // display: table / inline-table
	// ---- content-visibility and contain-intrinsic-size (LayoutEngine, layout_engine.cpp) ----
	bool in_skipped_contents(BoxId p_box); // some ancestor skips its contents (positioned_layout.cpp)
	bool cv_is_skipped(BoxId p_box) { return eng.cv_is_skipped(p_box); }
	uint8_t size_axes(BoxId p_box) { return eng.size_axes(p_box); }
	float contain_intrinsic(BoxId p_box, bool p_inline_axis) { return eng.contain_intrinsic(p_box, p_inline_axis); }
	// Lays out the table's grid, captions, rows and cells inside its already sized border box (border_rect.size.x is set, the
	// box's frame has its border box at the origin). Returns the content height (captions included). p_min_height: the
	// content height the table's own `height` asks for, or -1.
	float layout_table(BoxId p_table, float p_min_height);
	float table_intrinsic_width(BoxId p_table, IntrinsicMode p_mode, float &r_other); // border box; r_other is the width of the other mode (the grid gives both)
	void resolve_collapsed_borders(BoxId p_table); // sets border_override on a border-collapse: collapse table and its cells

	// ---- positioned_layout.cpp ----
	void layout_positioned(BoxId p_cb);
	// p_from_recorded_static: the box is laid out alone, so the static position is the one its last layout recorded (Box::abspos_static).
	void layout_one_positioned(BoxId p_box, const Rect2 &p_cb_padding_rect, bool p_from_recorded_static = false);
	Rect2 positioned_cb_rect(BoxId p_cb); // the padding box of the containing block of the boxes in positioned_children[p_cb]
	Rect2 positioned_cb_rect_for(BoxId p_box, BoxId p_cb); // the same for one box: the viewport layer's rectangle when it is in that layer (LayoutTree::layer_rect)

	// ---- ruby_layout.cpp ----
	BlockMargins layout_ruby_column(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height);
	// Puts a ruby column's base and annotation at the distance p_gap between their baselines (the line's level, p_gap < 0: the column's own) and
	// returns how much taller the column is than at its own level, above and below.
	void layout_ruby_level(BoxId p_box, float p_gap, float &r_top_extra, float &r_bottom_extra);

	// ---- layout_frame.cpp (writing modes) ----
	// Gives every box its frame, and the style it is seen with from the frame of the layout that places it (Box::style; the physical
	// one stays in Box::pstyle). False, and nothing changed, when no box is vertical. restore_frames() puts the physical styles back.
	bool assign_frames();
	void restore_frames();
	// An anchored box is laid out against its anchors in the page's own frame, whatever the writing mode of its containing block: it takes
	// its physical style and becomes the root of its own flow if its writing mode is vertical (the layout of what is inside it stays in its frame).
	uint8_t seat_in_page_frame(BoxId p_box); // the frame the box was seen in before
	// Turns the geometry of a laid-out subtree (the box itself included) by a map between frames.
	void map_frame_subtree(BoxId p_root, const FrameXf &p_xf);
	// The border-box width of a box whose frame differs from the one its parent is laid out in: its block size when the two are
	// orthogonal (it takes a layout to know it), its inline size otherwise.
	float intrinsic_cross(BoxId p_box, IntrinsicMode p_mode);

	// ---- anchor_layout.cpp ----
	void defer_anchored(BoxId p_box); // an absolutely positioned box that names an anchor waits until everything else is placed
	void layout_anchored(); // the pass that lays the waiting boxes out (and the ones their layout adds)
	bool anchored_ready(BoxId p_anchor); // lays out the waiting boxes an anchor is, or is inside, first; false on a cycle
	void layout_anchored_box(BoxId p_box);
	bool anchor_clipped(BoxId p_box, BoxId p_anchor);
	Rect2 anchor_visual_rect(BoxId p_box, BoxId p_anchor, bool p_fixed); // where an anchor is drawn for p_box: its box less the scroll of the containers it is in
	bool anchor_memo_holds(BoxId p_box); // a re-placement may leave the box where it is: nothing its last placement read has moved
	BoxId lookup_anchor(BoxId p_box, const StringName &p_name); // the anchor p_box finds under a name (anchor-scope applied), or INVALID_BOX
	BoxId anchor_scope_of(BoxId p_box, const StringName &p_name);
	BoxId lookup_anchor_uncached(BoxId p_box, const StringName &p_name, const LocalVector<BoxId> &p_list);
	void apply_relative_offsets(BoxId p_root = 0); // p_root != 0: the relative boxes below it, not it
};

// The em extent of text shaped with p_faces in p_style (ruby_layout.cpp); p_central: upright vertical text.
EmExtent ruby_run_em(FlowCtx &p_ctx, const ComputedStyle &p_style, const HashSet<RID> &p_faces, bool p_central, bool p_flipped);

// While it lives, a box whose contents are skipped has no children: the layout algorithms run over an empty box, which is all that
// skipping needs (they all start from first_child). Records the box's state (Box::contents_skipped) for paint, hit testing and geometry.
class ContentSkipScope {
	FlowCtx &ctx;
	BoxId id;
	BoxId first = INVALID_BOX, last = INVALID_BOX;
	bool inline_children = false;
	bool active = false;

public:
	ContentSkipScope(FlowCtx &p_ctx, BoxId p_id) :
			ctx(p_ctx), id(p_id) {
		Box &bx = ctx.b(id);
		const bool skipped = ctx.cv_is_skipped(id);
		bx.contents_skipped = skipped;
		if (skipped) {
			ctx.tree.has_skipped = true;
		}
		if (!skipped) {
			bx.contents_forced = false;
			return;
		}
		if (bx.contents_forced) {
			return; // laid out on demand (LayoutEngine::layout_skipped_contents): its descendants stay as they are
		}
		active = true;
		first = bx.first_child;
		last = bx.last_child;
		inline_children = bx.has_inline_children;
		bx.first_child = INVALID_BOX;
		bx.last_child = INVALID_BOX;
		bx.has_inline_children = false;
		bx.lines.clear();
	}
	~ContentSkipScope() {
		if (active) {
			Box &bx = ctx.b(id);
			bx.first_child = first;
			bx.last_child = last;
			bx.has_inline_children = inline_children;
		}
	}
};

} // namespace HtmlUI
