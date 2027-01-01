/**************************************************************************/
/*  layout_tree.h                                                         */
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

#include "../style/computed_style.h"
#include "css_counters.h"
#include "node_box_map.h"

#include "core/math/rect2.h"
#include "core/templates/hash_set.h"
#include "core/templates/rid.h"
#include "core/variant/dictionary.h"

class Font;

// The box tree and the layout engine. Box generation and block/inline/positioned layout belong to the flow work package
// (box_tree.cpp, block_layout.cpp, inline_layout.cpp, positioned_layout.cpp); flex and grid to the flexgrid work
// package (flex_layout.cpp, grid_layout.cpp). Shared helpers (layout_engine.cpp) belong to flow.
// Contract file: changing a declaration here needs the lead's agreement (modules/html_ui/DESIGN.md).
// All geometry is in CSS px, relative to the HtmlView's top-left (the initial containing block origin), y down.

namespace HtmlUI {

typedef uint32_t BoxId;
static constexpr BoxId INVALID_BOX = UINT32_MAX;

enum BoxType : uint8_t {
	BOX_BLOCK_CONTAINER, // block, flow-root, list-item, inline-block (as atomic inline), anonymous block
	BOX_INLINE, // non-atomic inline box (<span>); its children are inline content
	BOX_TEXT, // a run of text from one text node (or generated content)
	BOX_FLEX,
	BOX_GRID,
	BOX_REPLACED, // <img>, <svg>, <godot-slot>, form controls drawn natively
	BOX_LINE_BREAK, // <br>
};

struct EdgeSizes {
	float top = 0, right = 0, bottom = 0, left = 0;

	// By side, 0 to 3 in CSS order. Never (&top)[side]: indexing past a member is undefined, and the web build dropped the other three (task 1227).
	float &operator[](int p_side) { return p_side == 0 ? top : (p_side == 1 ? right : (p_side == 2 ? bottom : left)); }
	float operator[](int p_side) const { return p_side == 0 ? top : (p_side == 1 ? right : (p_side == 2 ? bottom : left)); }
};

// The fields of a TextFragment that only some fragments set: ruby, text-combine-upright, vertical text, text-overflow and ::first-line. Task 706
// (TXT-19): a fragment that is none of them (almost all) holds a null pointer instead of these 24 bytes.
struct TextFragmentRare {
	float combine_scale = 1.0f;
	float alpha_baseline = 0.0f;
	float inset = 0.0f;
	float unclipped_width = 0.0f;
	const ComputedStyle *style = nullptr;
};

// One fragment of a text box on one line: shaped text from the TextServer, positioned in view space.
struct TextFragment {
	RID shaped; // TextServer shaped text for this line's piece (owned by the LayoutTree; freed in clear()).
	Rect2 rect; // Border box of the fragment's line piece (x, y of its top-left; height = line box height share).
	float baseline = 0.0f; // y of the baseline in view space.
	int32_t text_start = 0; // Offsets into the text box's (whitespace-processed) text.
	int32_t text_end = 0;
	// The fragment is all of the text of a formatting context that is one simple line (recorded at the end of FlowCtx::layout_inline()): the min-content and
	// max-content widths of that line. Negative for every other fragment. What FlowCtx::patch_text() compares a new text with.
	float line_min = -1.0f;
	float line_max = -1.0f;
	bool ellipsis : 1;
	bool ellipsis_leading : 1; // the ellipsis is drawn before the text, not after it (a right-to-left line cut at its left)
	bool baseline_x : 1; // `baseline` is an x coordinate
	// text-combine-upright: the run is drawn horizontally, squeezed to combine_scale() of its width, centred in the one-em cell `rect` is.
	bool combined : 1;
	bool central : 1; // vertical text with the central baseline: `baseline` is the central one, `alpha_baseline()` the alphabetic baseline sideways glyphs sit on
	bool clamped : 1; // A line past -webkit-line-clamp: laid out, never painted.
	// Vertical text (layout/layout_frame.h). A fragment is laid out as a horizontal run in its flow's logical frame; once the frame is
	// turned into the page's, `rect` is the physical rectangle and `baseline` a coordinate on the physical axis the baseline's line is
	// perpendicular to: y for horizontal text, x for vertical (baseline_x).
	uint8_t flow = 0; // FlowFrame of the text's own flow: how the line runs on screen (0: horizontal)
	uint8_t orientation = 0; // TextOrientation of the text

	TextFragment() :
			ellipsis(false), ellipsis_leading(false), baseline_x(false), combined(false), central(false), clamped(false) {}
	TextFragment(const TextFragment &p_other) :
			TextFragment() {
		*this = p_other;
	}
	TextFragment(TextFragment &&p_other) noexcept :
			TextFragment() {
		*this = std::move(p_other);
	}
	TextFragment &operator=(const TextFragment &p_other) {
		if (this == &p_other) {
			return *this;
		}
		TextFragmentRare *copy = p_other.rare ? memnew(TextFragmentRare(*p_other.rare)) : nullptr;
		rare_free();
		shaped = p_other.shaped;
		rect = p_other.rect;
		baseline = p_other.baseline;
		text_start = p_other.text_start;
		text_end = p_other.text_end;
		line_min = p_other.line_min;
		line_max = p_other.line_max;
		ellipsis = p_other.ellipsis;
		ellipsis_leading = p_other.ellipsis_leading;
		baseline_x = p_other.baseline_x;
		combined = p_other.combined;
		central = p_other.central;
		clamped = p_other.clamped;
		flow = p_other.flow;
		orientation = p_other.orientation;
		rare = copy;
		return *this;
	}
	TextFragment &operator=(TextFragment &&p_other) noexcept {
		if (this == &p_other) {
			return *this;
		}
		TextFragmentRare *taken = p_other.rare;
		p_other.rare = nullptr;
		rare_free();
		shaped = p_other.shaped;
		rect = p_other.rect;
		baseline = p_other.baseline;
		text_start = p_other.text_start;
		text_end = p_other.text_end;
		line_min = p_other.line_min;
		line_max = p_other.line_max;
		ellipsis = p_other.ellipsis;
		ellipsis_leading = p_other.ellipsis_leading;
		baseline_x = p_other.baseline_x;
		combined = p_other.combined;
		central = p_other.central;
		clamped = p_other.clamped;
		flow = p_other.flow;
		orientation = p_other.orientation;
		rare = taken;
		return *this;
	}
	~TextFragment() { rare_free(); }

	// The rare fields. A setter given the default value of a fragment that has none allocates nothing.
	float combine_scale() const { return rare ? rare->combine_scale : 1.0f; }
	// The alphabetic baseline sideways glyphs of vertical text sit on (set for every vertical fragment, 0 for horizontal text).
	float alpha_baseline() const { return rare ? rare->alpha_baseline : 0.0f; }
	// Ruby text of a column wider than it (ruby-align): the glyphs start this far into `rect`, along the line (the rect is the whole column
	// width, as Range.getClientRects() gives it; the text is centred or spread in it).
	float inset() const { return rare ? rare->inset : 0.0f; }
	// Ellipsis fragments only: the width the text had before text-overflow cut it. Paint ignores it (the cut text is all
	// that is drawn); dump() adds a fragment of this width first, as Chrome's Range.getClientRects reports the clipped text.
	float unclipped_width() const { return rare ? rare->unclipped_width : 0.0f; }
	// The style the fragment is drawn with when it is not its box's: the first line of a block with ::first-line.
	const ComputedStyle *style() const { return rare ? rare->style : nullptr; }
	void set_combine_scale(float p_value) {
		if (rare || p_value != 1.0f) {
			rare_ensure()->combine_scale = p_value;
		}
	}
	void set_alpha_baseline(float p_value) {
		if (rare || p_value != 0.0f) {
			rare_ensure()->alpha_baseline = p_value;
		}
	}
	// Moves the alphabetic baseline with the fragment. A fragment with none (horizontal text) has nothing to move.
	void shift_alpha_baseline(float p_delta) {
		if (rare) {
			rare->alpha_baseline += p_delta;
		}
	}
	void set_inset(float p_value) {
		if (rare || p_value != 0.0f) {
			rare_ensure()->inset = p_value;
		}
	}
	void set_unclipped_width(float p_value) {
		if (rare || p_value != 0.0f) {
			rare_ensure()->unclipped_width = p_value;
		}
	}
	void set_style(const ComputedStyle *p_style) {
		if (rare || p_style) {
			rare_ensure()->style = p_style;
		}
	}

private:
	TextFragmentRare *rare = nullptr;
	void rare_free() {
		if (rare) {
			memdelete(rare);
			rare = nullptr;
		}
	}
	TextFragmentRare *rare_ensure() {
		if (!rare) {
			rare = memnew(TextFragmentRare);
		}
		return rare;
	}
};

// 56 bytes with single precision. With precision=double only the Rect2 is larger.
static_assert(sizeof(TextFragment) <= 40 + sizeof(Rect2), "TextFragment grew: put a rarely set field in TextFragmentRare (task 706, TXT-19)");

// One fragment of a non-atomic inline box on one line (for backgrounds/borders of <span>s split across lines).
struct InlineFragment {
	Rect2 border_rect;
	bool first = true; // has the inline-start edge
	bool last = true; // has the inline-end edge
};

struct LineBox {
	Rect2 rect; // view space
	float baseline = 0.0f;
	bool baseline_x = false; // the baseline is an x coordinate (the line runs down the page)
};

// Space offered to a box by its formatting context (CSS Sizing's available space).
struct AvailableSpace {
	enum Kind : uint8_t {
		DEFINITE,
		MIN_CONTENT,
		MAX_CONTENT
	};
	Kind width_kind = DEFINITE;
	float width = 0.0f;
	Kind height_kind = DEFINITE; // height is indefinite in block layout unless set
	float height = -1.0f; // -1 = indefinite
	// Used border-box sizes imposed by the caller (flex/grid items after flexing or stretching, absolutely positioned
	// boxes after solving their insets); -1 = none. min/max clamping is the caller's business when these are set.
	float forced_width = -1.0f;
	float forced_height = -1.0f;
};

// The inputs of one layout of a box, and what it gave (the layout cache, see Box::cache_cur).
struct LayoutCacheKey {
	AvailableSpace space;
	float cb_width = 0.0f;
	float cb_height = 0.0f;
	float forced_width = -1.0f;
	float forced_height = -1.0f;
	const ComputedStyle *style = nullptr;
	uint32_t plan = 0; // the multicol fragmentation plan the box was laid out with (FlowCtx::mc_plan_key()), 0 for none
};

struct CacheEntry {
	LayoutCacheKey key;
	bool valid = false;
	Vector2 size;
	float first_baseline = NAN; // relative to the top of the border box
	float last_baseline = NAN;
	EdgeSizes margin, padding, border;
	float content_height = 0.0f; // Box::content_height
	float margins[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; // block containers: the BlockMargins reported to the parent (top pos/neg, bottom pos/neg)
	bool through = false;
	bool float_dependent = false; // laid out beside floats of the formatting context it is in (they are not part of the key)
};

// What a multicol container did to the geometry of its content when it moved it into columns (MulticolState::place()), one entry per
// thing it moved, so the next layout can put the natural geometry (the one tall flow at the column width, which is what the layout
// cache keeps) back before it asks the content again. Everything is relative, so a container that moved as a whole after it was laid
// out (a parent's translation) still undoes exactly.
struct McUndo {
	enum Kind : uint8_t {
		SHIFT, // shift_subtree(box, d) was applied
		FRAG, // a block cut over columns: block_fragments set, border_rect the union of them, baselines moved
		LINES, // the line boxes of a cut inline formatting context moved by v[i]
		TEXT, // the fragments of a text box moved by v[i]
		INLINE, // the fragments of an inline box moved by v[i]
		FIRST_LINE, // the first line's background fragments of the formatting context moved by v[i]
		RULES, // the column rules of a nested container moved by v[i]
		RESIZE, // the border box was made d.y shorter (the spacing under the last row of a table that ends a set)
	};
	Kind kind = SHIFT;
	BoxId box = INVALID_BOX;
	Vector2 d; // SHIFT: the shift
	Rect2 r; // FRAG: the box as laid out in one flow: its position less the union of its pieces' position, and its size
	Vector2 baselines; // FRAG: how far the first and the last baseline moved
	LocalVector<Vector2> v;
};

// A multicol container nested in another one (the outer container's columns cut across it): the heights of the rows of columns the
// nested container is laid out in, one row per outer column it spans (see multicol_layout.cpp, "nested multicol").
struct McPlan {
	BoxId owner = INVALID_BOX; // the outer multicol container, which is the one that decided
	LocalVector<float> rows; // the first row's height (what is left of the outer column under the container's own top edge), then the outer columns'
	uint32_t key = 0; // nonzero, a hash of rows: part of the layout cache key
};

// What the outer container needs to know about a multicol container nested in it, written when the nested one is laid out.
struct McNested {
	float first_min = 0.0f; // the height its first column needs to hold anything (the first place a column may end)
	LocalVector<float> rows; // the heights of the rows of columns it was laid out in (one when it is not cut)
	bool single_set = true; // no column-span: all child, so one set of columns
};

// The tracks of one axis of a grid container as laid out (a box's `grid_used`), which getComputedStyle answers for
// grid-template-columns / -rows. `sizes` are the border-box-free track breadths in px, implicit tracks included; `names` is empty
// or holds one space-separated list of line names per line (sizes.size() + 1), only for the lines the template names. A subgrid
// axis has `sizes` only to count its lines.
struct GridUsedAxis {
	bool valid = false;
	bool subgrid = false;
	Vector<float> sizes;
	Vector<String> names;
};

// A record a box owns and makes when it first writes to it (task 699): a box is read by every pass over the tree, and the fields of ruby, grids,
// tables, markers, sticky and positioned boxes are used by a few of them. Reading gives the default record when there is none, so a read
// costs one branch and never allocates; copying the box copies the record. Boxes are moved by memory moves (LocalVector), which this allows.
template <typename T>
class BoxSide {
	T *ptr = nullptr;

public:
	BoxSide() = default;
	BoxSide(const BoxSide &p_other) {
		if (p_other.ptr) {
			ptr = memnew(T(*p_other.ptr));
		}
	}
	BoxSide(BoxSide &&p_other) noexcept :
			ptr(p_other.ptr) {
		p_other.ptr = nullptr;
	}
	BoxSide &operator=(const BoxSide &p_other) {
		if (this != &p_other) {
			T *copy = p_other.ptr ? memnew(T(*p_other.ptr)) : nullptr;
			if (ptr) {
				memdelete(ptr);
			}
			ptr = copy;
		}
		return *this;
	}
	BoxSide &operator=(BoxSide &&p_other) noexcept {
		if (this != &p_other) {
			if (ptr) {
				memdelete(ptr);
			}
			ptr = p_other.ptr;
			p_other.ptr = nullptr;
		}
		return *this;
	}
	~BoxSide() {
		if (ptr) {
			memdelete(ptr);
		}
	}
	bool exists() const { return ptr != nullptr; }
	const T &get() const {
		static const T defaults{}; // (braces: clang refuses a const object of a type with default member initialisers and no constructor otherwise)
		return ptr ? *ptr : defaults;
	}
	T &mut() {
		if (!ptr) {
			ptr = memnew(T);
		}
		return *ptr;
	}
	void reset() {
		if (ptr) {
			memdelete(ptr);
			ptr = nullptr;
		}
	}
};

// What few boxes use (Box::rare()). Every field is at its default in a box that never made the record, and the flags that say a field is set
// (Box::cross_valid, has_static_area, has_abspos_static, has_abspos_cb, has_border_override, ruby) stay in the box.
struct BoxRare {
	// A ruby column: how far its annotation reaches beyond the base block, towards the top of its frame (block start) and the bottom
	float ruby_top = 0.0f;
	float ruby_bottom = 0.0f;
	// A ruby column's annotation level (Blink puts the annotations of a line at one level, by the tallest em box of the bases and the deepest of the
	// annotations on it: layout_ruby_level()). The em reach of the base towards the annotation and of the annotation towards the base, how far the
	// annotation reaches away from the base, where the base's and annotation's baselines are in their blocks, the base block's height, and where the
	// two blocks are now (they move when the line gives the column another level). ruby_top and ruby_bottom are the column's own level's.
	float ruby_em_base = 0.0f;
	float ruby_em_ann = 0.0f;
	float ruby_ann_reach = 0.0f;
	float ruby_base_up = 0.0f; // the base's em extent towards the top and the bottom of the frame, and how far the annotation's far edge is from the base's
	float ruby_base_down = 0.0f; // baseline at the line's level (the line's spare space and the annotation's overflow, task 394)
	float ruby_ann_ext = 0.0f;
	float ruby_base_bl = 0.0f;
	float ruby_base_h = 0.0f;
	float ruby_ann_bl = 0.0f;
	float ruby_cur_base_y = 0.0f;
	float ruby_cur_ann_y = 0.0f;
	bool ruby_before = true;
	bool ruby_two = false; // both a base and an annotation: the column has a level
	float ruby_base_w = 0.0f; // a ruby column: the natural widths of its base and its annotation, along the line (ruby-overhang reads them)
	float ruby_ann_w = 0.0f;
	float ruby_ann_size = 0.0f; // and the annotation's font size
	// Where a box of another flow (frame_root) was left by layout_cross(): its rectangle in its parent's frame, its size in its own,
	// and the two frames. Kept up to date by shift_subtree() and map_frame_subtree(), so an incremental layout can turn what is
	// below it back into its own frame (task 253). Box::cross_valid is false for a box never laid out as one.
	Rect2 cross_rect;
	Vector2 cross_size;
	uint8_t cross_pf = 0;
	uint8_t cross_cf = 0;
	float cached_cross_min = -1.0f; // Intrinsic sizes seen from the parent's frame, for a box whose frame differs from it
	float cached_cross_max = -1.0f;
	// A text field's parts: how tall the one line is (Box::field_parts).
	float field_line = 0.0f;
	// The holder of a list marker: what a screen reader announces for it. The marker's text as written ("1. ", "\u2022 ", two spaces for an
	// image, which is what Chrome 159's tree names it), or where the counter style says how to speak it (speak-as other than auto) that
	// (CounterStyles::spoken_text()).
	String marker_announce;
	String marker_symbol; // the bullet the shape stands for ("\u2022"), what the box would have written; the box itself holds a zero width space
	int32_t marker_ascent = 0;
	float marker_start_shift = 0.0f;
	// A grid container: its tracks per axis (0 columns, 1 rows) as the last layout left them (layout/grid_layout.cpp).
	GridUsedAxis grid_used[2];
	// Out-of-flow children of a flex or grid container (flexgrid package): the container sets border_rect.position to the static position aligned
	// to the start, and static_area (view space) with the alignment of the box in it per axis (0 start, 1 center, 2 end) so positioned layout can
	// finish the alignment once the box's size is known (Box::has_static_area).
	Rect2 static_area;
	uint8_t static_align_x = 0;
	uint8_t static_align_y = 0;
	// An anchored box that the flow met in a vertical containing block: its static position (border_rect.position) is the corner the flow
	// starts a box at, which is the box's far edge on an axis (2) when the lines or the blocks start from the right or the bottom.
	uint8_t static_corner_x = 0;
	uint8_t static_corner_y = 0;
	// Where the flow left an absolutely positioned box (its static position) and where the padding box of its containing block was, as
	// the last layout_one_positioned() read them: border_rect.position holds the final place after that, so a layout of the box alone
	// (LayoutEngine::layout_incremental()) puts it back from here, moved with its containing block. Unset until the box has been laid out
	// as a positioned box (Box::has_abspos_static).
	Vector2 abspos_static;
	Vector2 abspos_static_cb;
	// A grid container that is the containing block of a grid-placed out-of-flow child: the grid area (view space, the
	// padding box the child is positioned in) replaces the container's own padding box as that child's containing block (Box::has_abspos_cb).
	Rect2 abspos_cb;
	// A table cell: how far the table moved its content down for vertical-align the last time it placed the cell, and the height it gave the cell
	// (task 702). A cell that answers from the layout cache holds its content as the table left it, so the table moves it by the difference.
	float cell_dy = 0.0f;
	float cell_h = -1.0f;
	// The used border widths of a cell or collapsed-borders table (Box::has_border_override).
	EdgeSizes border_override;
	// position: sticky (layout/sticky_layout.cpp): the shift currently applied to the box and its subtree.
	Vector2 sticky_shift;
	// How far position: relative moved the box from where the flow put it (positioned_layout.cpp): the scrollable overflow counts it where it was
	Vector2 rel_shift;
};

struct Box {
	BoxType type = BOX_BLOCK_CONTAINER;
	bool anonymous = false;
	bool inline_level = false; // participates in an inline formatting context (inline, inline-block, text, replaced inline)
	bool establishes_bfc = false;
	bool contains_float = false; // a float somewhere inside, up to the nearest box that establishes a block formatting context
	bool has_inline_children = false; // block container whose children are all inline-level (an IFC root)
	// content-visibility (layout/layout_engine.cpp): the last layout of this box did not lay its descendants out (hidden, or auto and not
	// relevant to the user), so they have no geometry, and neither paint nor a hit test goes into them. contents_forced: they were laid out
	// afterwards on demand (LayoutEngine::layout_skipped_contents(), for a geometry query), as Chrome does for getBoundingClientRect();
	// the geometry is then real but still not painted.
	bool contents_skipped = false;
	bool contents_forced = false;
	NodeId node = INVALID_NODE; // INVALID_NODE for anonymous boxes
	PseudoElement pseudo = PSEUDO_ELEMENT_NONE;
	const ComputedStyle *style = nullptr; // Anonymous boxes point at an owned anonymous style (LayoutTree::anonymous_styles)
	// The links and what a hit test asks of every child it passes over stay up here, in the first 64 bytes: a box is some 1 KB, and a walk over
	// siblings that reads further into it misses the cache once more for each of them.
	BoxId parent = INVALID_BOX;
	BoxId first_child = INVALID_BOX;
	BoxId last_child = INVALID_BOX;
	BoxId next_sibling = INVALID_BOX;
	bool position_hidden = false; // position-visibility hid it: not painted, not hit (anchor_layout.cpp)
	bool top_layer = false; // The box of an element in the top layer, or its ::backdrop box: painted and hit above everything else, in LayoutTree::top_layer order
	// Where this box, and what is inside it that is not clipped away, can be hit (the ink of its subtree in view space, without any
	// transform), set at the end of every layout by compute_overflow(). A hit test leaves out the children whose ink does not hold the
	// pointer, which is what keeps it from walking a list of thousands of rows. hit_ink_valid is false for a box no layout reached.
	// Both inks are kept relative to border_rect.position, so that a box that only moved (a cached subtree a grid track pushed along)
	// still holds them: compute_overflow() leaves such a subtree alone (task 413). hit_rect() and ink_rect() give them in view space.
	bool hit_ink_valid = false;
	bool scroll_below = false; // this box or one below it is a scroll container (compute_overflow() lists them, so it walks such a subtree)
	Rect2 hit_ink;
	Vector2 ink_size; // the size of the border box when both inks were settled: a parent that stretched a kept box since has made them stale
	// Writing modes (layout/layout_frame.h). `frame` is the box's own flow (FlowFrame of its writing-mode); while the tree is being laid
	// out, `style` is the physical style seen from `view_frame`, the frame of the layout that places the box (its parent's, or its
	// containing block's for an absolutely positioned box), and `pstyle` the physical one. Outside a layout, and in a tree with no
	// vertical box, view_frame == frame == 0 and style == pstyle.
	uint8_t frame = 0;
	uint8_t view_frame = 0;
	bool orthogonal = false; // frame is vertical and the parent's is not, or the other way round: the box's inline size is its physical height (or width)
	bool frame_root = false; // frame differs from the parent's: the box starts an independent formatting context in its own frame
	bool rel_done = false; // relative offsets below this box were applied in its own frame (positioned_layout.cpp)
	bool cross_valid = false; // false for a box never laid out as a box of another flow (BoxRare::cross_rect and the rest are then unset)
	uint8_t ruby = 0; // CSS Ruby: 1 a ruby column (an atomic inline), 2 its base (an anonymous block), 3 its annotation (a <rt>); see layout/ruby_layout.cpp
	const ComputedStyle *pstyle = nullptr;

	BoxId containing_block = INVALID_BOX; // for absolute/fixed: the box whose padding box is the CB
	bool content_image = false; // A replaced box made by `content: <image>` on an element or a pseudo-element: it paints the image its style's single_content_image() names

	// Results. Position of the border box in view space; size of the border box.
	Rect2 border_rect;
	EdgeSizes margin, border, padding; // used values, px
	float content_height = 0.0f; // What a block container's content needed, whatever height it was given: a table cell centres this in the row
	float first_baseline = NAN; // view-space y, NAN when none
	// A text field (<input> drawn by the form code) with internal parts that sit inside its content box (the number spin button, the search
	// cancel button): the parts' containing block is the content box, as tall as one line (`BoxRare::field_line`) and centred in it (Blink's
	// text-field container), not the padding box.
	bool field_parts = false;
	bool border_edge_baseline = false; // An inline-level box whose baseline is its border box's bottom edge, not its margin box's (checkbox, radio, range: Blink).
	float last_baseline = NAN;
	Vector2 scroll_size; // scrollable overflow size, for scroll containers
	Vector2 scroll_offset; // current scroll position (set by the view): how far the window is from the start of the scrollable overflow
	// Where the scrollable overflow starts, relative to the scrollport, when it reaches before it: <= 0 on an axis whose flow runs towards
	// the top or the left (vertical-rl lines stack leftwards, vertical lines can run upwards; layout/layout_engine.cpp compute_overflow()).
	// scroll_size includes that part; the window is `scroll_offset + scroll_min` from the scrollport's own origin, which is what
	// scroll_position() gives and what moves the content when it is drawn, hit and measured.
	Vector2 scroll_min;
	Vector2 scroll_position() const { return scroll_offset + scroll_min; }
	// The room the scrollbars of a scroll container take inside its padding box (classic scrollbars only; the padding above already
	// includes it). Zero for overlay scrollbars.
	EdgeSizes scrollbar;
	// The ink of this box and of what is inside it, as compute_overflow() last settled it (what the box adds to its parent's scrollable
	// overflow, before the parent applies the box's transform): kept so a layout of a region can recompute the boxes above it from their
	// children's, and stop where one's did not change.
	Rect2 overflow_ink;
	_FORCE_INLINE_ Rect2 ink_rect() const { return Rect2(overflow_ink.position + border_rect.position, overflow_ink.size); }
	_FORCE_INLINE_ Rect2 hit_rect() const { return Rect2(hit_ink.position + border_rect.position, hit_ink.size); }

	// Text boxes: the processed text (after white-space collapsing and text-transform) and its fragments.
	String text;
	// The text box of a symbol list marker that Blink draws as a shape (list-style disc, circle, square): 1 disc, 2 circle, 3 square, 0 for
	// any other box. The glyph in the box is never painted; BoxRare::marker_ascent is the font's rounded ascent the shape's size and place come from
	// (ListMarker::RelativeSymbolMarkerRect), and BoxRare::marker_start_shift how far Blink's marker fragment starts from this box's start edge.
	uint8_t marker_shape = 0;
	// Text boxes of a DOM text node: the part of the node's text this box shows (code points [raw_begin, raw_end) of it; raw_end -1 is to
	// the end). ::first-letter splits a text node's box in two.
	int32_t raw_begin = 0;
	int32_t raw_end = -1;
	Vector<TextFragment> text_fragments;
	// Text text-overflow: ellipsis cut away (Chrome keeps it where it would be: the dump and Range.getClientRects report it). Never drawn,
	// hit or selected; `after` is how many of text_fragments come before it.
	struct HiddenText {
		int32_t after = 0;
		Rect2 rect;
	};
	Vector<HiddenText> hidden_text;
	Vector<InlineFragment> inline_fragments; // BOX_INLINE only, and the first line's one rectangle of an inline formatting context root with first_line_style
	const ComputedStyle *first_line_style = nullptr; // IFC root: the background of its ::first-line (only those properties are set), painted over inline_fragments[0]
	// Multi-column layout (multicol_layout.cpp). A block container cut over several columns has one rectangle per column it
	// reaches here (border_rect is their union, as getBoundingClientRect() reports it); `first` and `last` say which carry the
	// block-start and block-end edges (box-decoration-break: slice). Empty for a box that sits in one column.
	Vector<InlineFragment> block_fragments;
	// A multicol container: the rectangles its column rules are drawn in (view space), one between each two filled columns.
	Vector<Rect2> column_rules;

	// An inline box that has block-level children is split around them (CSS 2 section 9.2.1.1): the element's principal box
	// is the first piece, each later piece is a BOX_INLINE box with split_primary set to it, and the blocks sit between the
	// pieces in the enclosing block container. Only the first piece has the inline-start edge, only the last the end edge.
	BoxId split_primary = INVALID_BOX; // continuation pieces: the principal box
	BoxId split_tail = INVALID_BOX; // principal boxes: the latest piece (box generation only)
	bool no_start_edge = false; // no margin/border/padding on the inline-start side (a continuation piece)
	bool no_end_edge = false; // no margin/border/padding on the inline-end side (a piece followed by a block)
	Vector<LineBox> lines; // IFC roots only
	RID paragraph; // IFC roots only: the shaped paragraph the text fragments were cut from (freed in clear()).

	// Replaced boxes.
	Vector2 intrinsic_size = Vector2(-1, -1); // -1 = none
	float intrinsic_baseline = NAN; // leaf boxes with an intrinsic size: first baseline measured from the border-box top
	float intrinsic_ratio = 0.0f;

	// Intrinsic size cache (cleared when the box is marked dirty).
	float cached_min_content = -1.0f;
	float cached_max_content = -1.0f;
	// The last min-content and max-content width worked out for the box (-1: none yet). Unlike the two above they are not cleared when the box
	// is marked dirty: the incremental layout that stops at a box compares them with the new ones, since what a box's parents read of it
	// is that, its size and its baselines (task 623).
	float seen_min_content = -1.0f;
	float seen_max_content = -1.0f;
	uint8_t soft_misses = 0; // times in a row that laying the box out alone came out another size: the next edits skip it for a while (task 623)

	// Imposed by a flex or grid container on its items (flexgrid package): the border-box size the item must get instead
	// of the one its width/height properties would give (flexed main size, stretched cross size, grid area). -1 = none.
	// layout_box() and the formatting contexts honour them; the container resets them to -1 after the item's layout.
	float forced_width = -1.0f;
	float forced_height = -1.0f;
	// Out-of-flow children of a flex or grid container, and the other positioned fields: the flags are here, and the rest (BoxRare::static_area
	// and its alignment, BoxRare::abspos_static, BoxRare::abspos_cb) is set only when the flag is, in the side record.
	bool has_static_area = false;
	bool has_abspos_static = false;
	bool has_abspos_cb = false;

	// The inputs of the last layout_box() call on this box, so the incremental layout can lay it out again in isolation
	// (perf package, layout_engine.cpp).
	AvailableSpace last_space;
	float last_cb_width = 0.0f;
	float last_cb_height = 0.0f;
	float last_forced_width = -1.0f; // Box::forced_width / forced_height at that call.
	float last_forced_height = -1.0f;
	bool has_last_input = false;

	// The layout cache (incremental layout under auto-size ancestors, layout_engine.cpp). A box that is not dirty keeps the
	// geometry of its subtree between layouts, together with the inputs that geometry was computed from: asked for the same
	// result again (same available space, containing block, forced size and style), the incremental layout translates the
	// subtree instead of laying it out. Only block containers, flex containers and grid containers are cached.
	// cache_cur describes the geometry that is there. A parent that lays a child out twice (flex and grid measure an item, then
	// place it) leaves cache_prev: what the other call gave, without the geometry. Asked for those inputs again, the box answers
	// with that summary (its size, baselines and edges), and the geometry stays for the call that follows with cache_cur's.
	// cache_prev is not in the box (a box laid out for two sets of inputs is the exception): cache_prev() gives it, an invalid entry when none was made.
	CacheEntry cache_cur;
	bool summary_state = false; // the box reports cache_prev's results over cache_cur's geometry: the next call must be cache_cur's
	Vector2 anchor; // where the box's border box top-left is in the cached geometry (border_rect.position, which a caller may zero first)
	bool frag_top = false; // a table cell whose row a multicol cut through: Chrome aligns its content to the top whatever vertical-align says
	// A table cell: how far the table moved its content down for vertical-align the last time it placed the cell, and the height it gave the cell
	// (task 702). A cell that answers from the layout cache holds its content as the table left it, so the table moves it by the difference.
	// A block a column-span: all descendant splits in two (multicol_layout.cpp): bit 1, the part laid out now continues one from above (its
	// block-start edges are in the piece before), bit 2, it carries on below (its block-end edges are in the piece after). resolve_edges()
	// leaves those edges out. Set only while the multicol container lays the pieces out and cleared after, so nothing else sees it.
	uint8_t mc_cut = 0;
	bool lazy_origin = false; // a cached block was kept where it is: the next move_box() counts from `anchor`, not from the origin
	uint32_t laid_pass = 0; // LayoutEngine::cache_pass in which the geometry was laid out (its relative offsets are not applied until the pass ends)
	uint32_t hit_pass = 0; // LayoutEngine::cache_pass of the incremental layout that kept this subtree
	uint32_t leak_pass = 0; // LayoutEngine::cache_pass in which a positioned box below has a containing block above this one
	bool hfw_valid = false; // height_for_width() of the last width asked, valid while the box's content is unchanged
	float hfw_width = 0.0f;
	float hfw_height = 0.0f;

	// Tables (layout/table_layout.cpp): the used border widths of a cell or collapsed-borders table, which come from the
	// collapsed grid lines and not from the box's own style (set when the box tree is built), are BoxRare::border_override, set when this is.
	bool has_border_override = false;

	// What few boxes use is in two records a box makes when it first needs them, and a copy of the box copies them: rare() (BoxRare) is read from
	// the default one when the box has none, and rare_mut() makes it, so a read never allocates. cache_prev() and cache_prev_mut() are the same
	// for the second layout cache entry.
	const BoxRare &rare() const { return _rare.get(); }
	BoxRare &rare_mut() { return _rare.mut(); }
	bool has_rare() const { return _rare.exists(); }
	void reset_rare() { _rare.reset(); }
	const CacheEntry &cache_prev() const { return _cache_prev.get(); }
	CacheEntry &cache_prev_mut() { return _cache_prev.mut(); }
	bool has_cache_prev() const { return _cache_prev.exists(); }
	// The bytes of the records this box made (not the box itself).
	uint64_t side_bytes() const { return (_rare.exists() ? sizeof(BoxRare) : 0) + (_cache_prev.exists() ? sizeof(CacheEntry) : 0); }

	Rect2 content_rect() const;
	Rect2 padding_rect() const;
	Rect2 scrollport_rect() const; // the padding box less the scrollbars: what scrolls
	Rect2 margin_rect() const;

private:
	BoxSide<BoxRare> _rare;
	BoxSide<CacheEntry> _cache_prev;
};

// One segment of a grid line of a border-collapse table, as Blink paints it (TablePainter::PaintCollapsedBorders): a rectangle of the
// winning border's width, centred on the grid line, along the cell column or row it borders. Where lines cross, the one that
// wins the joint runs through it and the others stop half its width short (ComputeEdgeJoints).
struct CollapsedEdge {
	BoxId box = INVALID_BOX; // whose border paints it (a cell or the table)
	uint8_t side = 0; // which side of that box (colour and style)
	bool horizontal = false; // a piece of a horizontal grid line (painted as a top border), else of a vertical one (a left border)
	int line = 0; // the grid line it lies on: the row line of a horizontal edge, the column line of a vertical one
	int seg = 0; // the column of a horizontal edge, the row of a vertical one: its extent is that between two lines
	float width = 0.0f;
	float start_shift = 0.0f; // added to where the segment starts and ends along the line (a joint it wins extends it)
	float end_shift = 0.0f;
};

// The grid of a border-collapse table: its edges in paint order, and where the grid lines are, relative to the table's border box.
struct CollapsedGrid {
	LocalVector<CollapsedEdge> edges;
	LocalVector<float> col_lines; // ncols + 1
	LocalVector<float> row_lines; // nrows + 1
};

// What layout passes since the last clear() changed (task 397): read by the retained display list so a frame rebuilds
// only the chunks of boxes that moved, resized, or were rebuilt, rather than the whole page.
struct LayoutDamage {
	// How many boxes may be marked before the whole tree counts as damaged. It starts here, and an incremental layout of a large tree
	// raises it with the size of the tree (LayoutEngine::layout_incremental()): a grid whose column grew moves every cell to its right,
	// each of them is marked, and rebuilding everything for a part of the tree costs more than rebuilding the part (task 413).
	static constexpr uint32_t MIN_LIMIT = 256;
	uint32_t limit = MIN_LIMIT;
	bool full = true; // Whole tree must be rebuilt (initial layout, clear(), full layout, vertical flows, or damage cap exceeded).
	bool structural = false; // Boxes were added, removed, or replaced under an owner.
	bool positioned_changed = false; // An out-of-flow box was added, removed, or re-placed against an outside containing block.
	bool document_scroll_changed = false; // LayoutTree::document_scroll_size or boxes[0].scroll_min changed.
	uint32_t patched_in_place = 0; // How many of subtree_boxes are there only because a text or a width was set in place (mark_patched()): no box came, went or changed its style in kind.
	LocalVector<BoxId> subtree_boxes; // Boxes whose entire subtree may have changed or moved.
	LocalVector<BoxId> self_boxes; // Boxes whose own geometry, edges, scroll size, or child list changed (unchanged cached children kept).

	// What is in the two lists, by box (1 subtree, 2 self), so that marking a box twice is answered at once, not by a walk of the lists:
	// thousands of boxes are marked when a grid track changes.
	LocalVector<uint8_t> marks;

	void clear() {
		full = false;
		structural = false;
		positioned_changed = false;
		document_scroll_changed = false;
		limit = MIN_LIMIT;
		_forget();
	}
	void mark_full() {
		full = true;
		structural = true;
		_forget();
	}
	void mark_subtree(BoxId p_box) {
		if (full || p_box == INVALID_BOX) {
			return;
		}
		if (_marked(p_box, 1)) {
			return;
		}
		if (subtree_boxes.size() + self_boxes.size() >= limit) {
			mark_full();
			return;
		}
		_mark(p_box, 1);
		subtree_boxes.push_back(p_box);
	}
	// A text of the same measure or a width nothing else reads (FlowCtx::patch_text(), patch_width()).
	void mark_patched(BoxId p_box) {
		const uint32_t before = subtree_boxes.size();
		mark_subtree(p_box);
		patched_in_place += !full && subtree_boxes.size() > before ? 1 : 0;
	}
	bool only_patched_in_place() const {
		return !full && !structural && !positioned_changed && !document_scroll_changed && self_boxes.is_empty() && !subtree_boxes.is_empty() && patched_in_place == subtree_boxes.size();
	}
	void mark_self(BoxId p_box) {
		if (full || p_box == INVALID_BOX) {
			return;
		}
		if (_marked(p_box, 3)) {
			return;
		}
		if (subtree_boxes.size() + self_boxes.size() >= limit) {
			mark_full();
			return;
		}
		_mark(p_box, 2);
		self_boxes.push_back(p_box);
	}
	bool is_empty() const {
		return !full && !structural && !positioned_changed && !document_scroll_changed && subtree_boxes.is_empty() && self_boxes.is_empty();
	}

private:
	bool _marked(BoxId p_box, uint8_t p_mask) const {
		return p_box < marks.size() && (marks[p_box] & p_mask) != 0;
	}
	void _mark(BoxId p_box, uint8_t p_bit) {
		if (p_box >= marks.size()) {
			const uint32_t old = marks.size();
			marks.resize(MAX((uint32_t)p_box + 1, old * 2));
			for (uint32_t i = old; i < marks.size(); i++) {
				marks[i] = 0;
			}
		}
		marks[p_box] |= p_bit;
	}
	void _forget() {
		for (BoxId b : subtree_boxes) {
			marks[b] = 0;
		}
		for (BoxId b : self_boxes) {
			marks[b] = 0;
		}
		subtree_boxes.clear();
		self_boxes.clear();
		patched_in_place = 0;
	}
};

// The CSS counters in scope at every element of the page, as the last build left them (task 745): `entry` is what stood before the element
// applied its own counter properties, `exit` what the element after it sees. A rebuild of one subtree starts from `entry`, and is
// told apart from a rebuild that changed what the rest of the page sees by `exit`. Made by FlowCtx while it builds a page whose styles
// have counters (StyleResult::may_have_counters); `complete` says every element built since the last full build is in it.
struct CounterStates {
	struct Pair {
		LocalVector<CounterScope::Instance> entry;
		LocalVector<CounterScope::Instance> exit;
	};
	HashMap<NodeId, Pair> nodes;
	uint32_t instances = 0; // counters held, over every entry and exit
	bool complete = true;
	bool reversed = false; // some element built since the last full build holds a counter that counts down (reversed()): its start value counts what is in its scope
	bool lists_only = false; // the page has no counters of its own: only the lists and the children of lists are in `nodes` (their list-item counter is all there is)
	// What it may hold: a page that nests deep with many counters would make the snapshots outgrow the page. Past this a page is laid out in full.
	static constexpr uint32_t MAX_INSTANCES = 1u << 19;

	void clear() {
		nodes.clear();
		instances = 0;
		complete = true;
		reversed = false;
		lists_only = false;
	}
};

// What a laid-out paragraph (a block with inline content) remembers of its layout, so that a layout at another width that breaks it into the
// same lines moves its results instead of making them again (task 707, TXT-7). Only a paragraph of plain text and inline boxes, one line or
// lines aligned to the start, has one (inline_layout.cpp, keep_paragraph()).
struct ParagraphKeep {
	uint64_t signature = 0; // what the paragraph was made of: its text, fonts, styles, widths of every character (inline_layout.cpp, ifc_signature())
	const ComputedStyle *style = nullptr; // the block's style when it was laid out
	LocalVector<int> ends; // the offset each line but the last ends at (empty for one line)
	int line_count = 0;
	int fragments = 0; // text and inline fragments of the boxes in it, which must all be there
	float top_gap = 0.0f; // the first line's top less the content box's top
	float offset = 0.0f; // how far the one line is moved from the start edge by text-align (the offset of the line loop)
	float used = 0.0f; // the width of the one line
	uint8_t align = 0; // the text-align the one line was laid out with (TextAlign)
};

// Why a partial (incremental) layout gave up and the page was laid out in full: LayoutTree::incremental_bails counts each (task 620).
// HtmlView.get_update_stats() reports the counts as "incremental_bail_reasons": a new reason is a new entry here, in
// incremental_bail_name() and in the class XML.
enum IncrementalBail : uint8_t {
	INCREMENTAL_BAIL_NONE,
	INCREMENTAL_BAIL_NOT_RETAINED, // incremental layout is off, there is no retained layout, or it is of other styles
	INCREMENTAL_BAIL_VIEWPORT_FLOWS, // the viewport changed on a page with vertical flows, skipped contents or content-visibility: auto
	INCREMENTAL_BAIL_DEAD_BOXES, // dropped boxes outnumber the live ones: a full layout compacts them
	INCREMENTAL_BAIL_COUNTERS, // the page has counters the incremental path cannot follow
	INCREMENTAL_BAIL_TOP_LAYER, // the top layer changed, or the page is in a state the placed-apart boxes cannot follow
	INCREMENTAL_BAIL_SPLIT_GROUPS, // inlines split around blocks reach across siblings
	INCREMENTAL_BAIL_COLLAPSED_TABLES, // collapsed table borders are resolved for a whole table
	INCREMENTAL_BAIL_NO_OWNER, // a change reaches no owner box (the root, or nothing a box stands for)
	INCREMENTAL_BAIL_PLACED_APART_UNCONFINED, // top layer or anchored boxes on a page whose change is not confined to regions
	INCREMENTAL_BAIL_TOP_LAYER_IN_REGION, // a region holds a box of the top layer
	INCREMENTAL_BAIL_ANCHORED_IN_REGION, // a region holds an anchored box
	INCREMENTAL_BAIL_ANCHOR_IN_REGION, // a region holds the implicit anchor of an anchored box
	INCREMENTAL_BAIL_ANCHOR_INDEX_IN_REGION, // a region holds a box an anchored box can be placed by
	INCREMENTAL_BAIL_COUNTERS_REBUILD, // the rebuilt part brought counters in, or changed what the rest of the page reads of them
	INCREMENTAL_BAIL_NEW_ANCHOR_POSITIONING, // a new box uses anchor positioning
	INCREMENTAL_BAIL_NEW_COLLAPSED_TABLE, // a new box is a table with collapsed borders
	INCREMENTAL_BAIL_SPLIT_GROUPS_REBUILD, // the rebuild made inlines split around blocks
	INCREMENTAL_BAIL_NEW_ANCHOR_OUTSIDE, // a new anchor may be the one an anchored box outside looks for
	INCREMENTAL_BAIL_FRAME_CHANGED, // a positioned box came or went, or the page's own flow changed
	INCREMENTAL_BAIL_POSITIONED_IN_FRAME, // a positioned box inside another one's frame is placed from there
	INCREMENTAL_BAIL_RELATIVE_IN_FRAME, // a relative offset is applied in the frame of a box of another flow
	INCREMENTAL_BAIL_FLOW_TURNED, // the page was in a vertical flow and no frame says so now
	INCREMENTAL_BAIL_SOFT_ABORT, // a soft region left a box that has to be laid out again
	INCREMENTAL_BAIL_PLACED_APART_NOT_DONE, // the regions did not settle and the page has top layer or anchored boxes
	INCREMENTAL_BAIL_SUMMARY_GUARD, // a cached box answered from a summary and was not laid out again
	INCREMENTAL_BAIL_COUNT,
};

// The key of a reason in HtmlView.get_update_stats() ("none" for INCREMENTAL_BAIL_NONE).
const char *incremental_bail_name(IncrementalBail p_reason);

class LayoutTree {
public:
	LocalVector<Box> boxes; // boxes[0] is the initial containing block (viewport); its child is the root element's box
	// The document the boxes were made from, set when a layout starts (LayoutEngine::attach) and kept: what offset-path: url(#id) reads
	// to find its SVG element when the matrix of a box is made. Null for a hand-built tree.
	const Dom *dom = nullptr;
	// The computed styles of that document, kept with it: whether the element a url(#id) names is rendered (display) is read from here.
	const struct StyleResult *styles = nullptr;
	LocalVector<ComputedStyle *> anonymous_styles; // owned
	// The ::first-line styles of each block that has them, in anonymous_styles: a layout of the block writes its styles into these again
	// instead of making new ones (task 707, TXT-15), so a block laid out a thousand times keeps the styles of one layout.
	bool paragraph_keep_enabled = true; // false: every paragraph is laid out in full (what the tests compare the kept ones with)
	HashMap<BoxId, ParagraphKeep> paragraph_keeps; // by the block of each paragraph that can keep its lines when the width changes (task 707, TXT-7)
	HashMap<uint64_t, LocalVector<ComputedStyle *>> first_line_styles; // key: the block's node (its box is made again by an edit of its content), or its box when it has none
	NodeBoxMap node_to_box; // principal box of each element / text node that generated one (an array by node id: layout/node_box_map.h)
	// Boxes the box tree builder made and then left out of their parent's list of children (white space between blocks, white space
	// only items of a flex container), by parent. They keep their node_to_box entry; an incremental rebuild frees them with the parent.
	HashMap<BoxId, LocalVector<BoxId>> dropped_children;
	// By border-collapse table: the lines its borders are painted along (layout/table_layout.cpp, resolve_collapsed_borders()).
	HashMap<BoxId, CollapsedGrid> collapsed_grids;
	float viewport_width = 0.0f;
	float viewport_height = 0.0f;
	// The viewport layer (task 632): the rectangle, in the view's own coordinates (it starts above and left of the view when the
	// view is not at the corner of its viewport), that a top layer element in the viewport layer is laid out in instead of the view.
	// The view sets both before a layout and a clear() does not touch them; layer_active is what the last layout found: some top
	// layer element is in the viewport layer, so the page is clipped to the view by the paint and the hit test, not the view's own clip.
	Rect2 layer_rect;
	bool layer_available = false;
	bool layer_active = false;
	bool in_viewport_layer(const Dom &p_dom, BoxId p_box) const; // a box of the top layer (or its ::backdrop) that the viewport layer holds
	bool scan_viewport_layer(const Dom &p_dom) const; // whether any entry of the top layer is in it
	Vector2 document_scroll_size;
	// Absolutely/fixed positioned boxes by the box whose padding box is their containing block (flow package).
	HashMap<BoxId, LocalVector<BoxId>> positioned_children;
	// The top layer, back to front (Dom::get_top_layer()): each element that generated a box, with its ::backdrop box (a child
	// of the initial containing block) when it has one. Their containing block is the initial containing block, whatever
	// their ancestors are, and the paint and hit test visit them last, in this order.
	struct TopLayerEntry {
		NodeId node = INVALID_NODE;
		BoxId box = INVALID_BOX;
		BoxId backdrop = INVALID_BOX;
	};
	LocalVector<TopLayerEntry> top_layer;
	LocalVector<NodeId> top_layer_nodes; // the DOM's list it was built from
	// Anchor positioning (anchor_layout.cpp): the absolutely positioned boxes that name an anchor wait here, in the order layout met
	// them, until everything else is placed; then each is laid out against its anchor (and the ones its own layout meets after it).
	LocalVector<BoxId> anchored;
	uint32_t anchored_next = 0;
	HashMap<BoxId, uint8_t> anchored_state; // 1 waiting, 2 being laid out, 3 done
	HashMap<BoxId, Vector2> anchored_static; // the static position the flow left each anchored box at (a re-placement starts from it)
	HashMap<BoxId, const ComputedStyle *> anchored_base; // the style each anchored box had before a try-fallback replaced it (a re-placement starts from it)
	// Where each anchored box ended up against its default anchor, for @container anchored() (style/ asks after layout).
	struct AnchorPlacement {
		bool fallback_used = false; // a position-try fallback (not the box's own styles) placed it
		PositionTryOption fallback; // which
		uint8_t side = 0; // AnchorSide: which side of its anchor the box is on (the nearer one for a box placed diagonally)
		uint8_t corner = 0; // AnchorCorner
		uint8_t writing = 0; // AnchorWriting bits of the box's own writing mode
	};
	HashMap<BoxId, AnchorPlacement> anchor_placement;
	bool anchor_trial = false; // a try-fallback layout is running: the boxes it meets wait in anchor_trial_deferred
	LocalVector<BoxId> anchor_trial_deferred;
	Rect2 anchor_last_avail; // what layout_one_positioned() last said about an anchored box: the inset-modified containing block it fits in,
	LocalVector<BoxId> anchor_last_refs; // the anchors it was positioned by (position-visibility: anchors-visible)
	bool anchor_last_failed = false; // and whether an anchor() or anchor-size() of it found no anchor
	HashMap<StringName, LocalVector<BoxId>> anchor_index; // anchor-name -> the boxes that carry it, in tree order (built when the pass starts)
	bool has_anchored = false; // Some box is positioned against an anchor: layout is not incremental then
	bool cb_width_free = true; // (tests) false: the width of a box's containing block is in the layout cache key of every box, as it was before task 687
	uint32_t anchor_epoch = 1;
	// Task 703: what a re-placement of an anchored box (a scroll) can leave alone. All of it dates from one layout (anchor_epoch, bumped by
	// every layout pass and by a skipped box's layout) and is dropped by clear().
	struct AnchorMemoDep {
		BoxId anchor = INVALID_BOX;
		Rect2 rect; // where the anchor was drawn (the scroll of its containers taken off) when the box was placed
		bool clipped = false; // whether the boxes it is drawn inside clipped it away then (position-visibility: anchors-visible)
	};
	struct AnchorMemo {
		uint32_t epoch = 0;
		Rect2 cbr; // the containing block's rectangle
		Vector2 viewport;
		Vector2 static_position;
		const ComputedStyle *base = nullptr;
		LocalVector<AnchorMemoDep> deps; // every anchor the placement read
	};
	// The styles of a box's try-fallbacks, made once for a layout: they are owned by anonymous_styles and re-written in place, so a box
	// that is placed again and again keeps the same few styles (it used to keep one more for every placement that picked a fallback).
	struct AnchorOptions {
		uint32_t epoch = 0;
		const ComputedStyle *base = nullptr;
		Vector2 viewport;
		uint8_t writing = 0;
		LocalVector<ComputedStyle *> by_fallback; // the style of each fallback tried so far in this layout (null: it could not be made)
		LocalVector<ComputedStyle *> spare; // made before and not needed by this layout
	};
	// What the anchored boxes keep between placements (task 703). Made when the first anchored box is placed: a view with no anchored box
	// carries one pointer for all of it. Dropped with the tree; clear() empties the tables and leaves the statistics.
	struct AnchorReuse {
		HashMap<BoxId, AnchorMemo> memo; // a box whose last placement can stand while its inputs are what they were
		HashMap<BoxId, AnchorOptions> options;
		HashMap<StringName, HashMap<BoxId, BoxId>> lookups; // lookup_anchor() answers of this layout, by name and positioned box
		LocalVector<uint32_t> marks; // scratch of AnchorSession::visual_rect(): the boxes of one chain
		uint32_t mark_stamp = 0;
		LocalVector<AnchorMemoDep> *deps = nullptr; // where visual_rect() notes the anchors the box being placed reads
		LocalVector<BoxId> replaced; // the boxes a re-placement laid out again
		uint32_t index_epoch = 0; // the epoch anchor_index was made in
		bool reposition = false; // reposition_anchored() is running: a box whose inputs have not moved stands
		uint32_t parts = 31; // (tests) which of the reuses are on: 1 a box that stands, 2 the styles of the options, 4 the lookups, 8 the index, 16 no second layout of the chosen option
		bool reuse_enabled = true; // (tests) false: every placement is made in full, the styles are made again and one is kept for each
		uint32_t placements = 0; // Statistics: anchored boxes laid out (with all their tries). Not reset by clear().
		uint32_t miss[8] = {}; // why a box was placed again: no memo or one of another layout, base style, static position, viewport, containing block, anchor not ready, anchor moved
		uint32_t skips = 0; // ... and the ones a re-placement left as they were
		uint32_t trials = 0; // ... and the layouts of a box's options (a box with fallbacks is laid out once for each it tries, and once more for the one it keeps)
	};
	AnchorReuse *anchor_reuse_state = nullptr;
	AnchorReuse &ar() {
		if (!anchor_reuse_state) {
			anchor_reuse_state = memnew(AnchorReuse);
		}
		return *anchor_reuse_state;
	}
	bool anchor_part(uint32_t p_bit) {
		const AnchorReuse &r = ar();
		return r.reuse_enabled && (r.parts & p_bit) != 0;
	}
	// The fonts the shaped text above was made with. A shaped run only holds font RIDs, and FontResolver's cache (a global every
	// HtmlView clears when it reloads its @font-face rules) is not what keeps them alive: without these references another view's
	// reload frees the font, and with it its glyph atlas, under text that is still on screen (solid boxes where the glyphs were).
	LocalVector<Ref<RefCounted>> fonts_in_use; // Fonts (RefCounted so this header needs no font.h)
	HashSet<uint64_t> fonts_in_use_ids; // the same fonts by object id (never given out twice), so a page with dozens of fonts does not scan them for each run (task 707, TXT-20)
	void keep_font(const Ref<RefCounted> &p_font) {
		if (p_font.is_null()) {
			return;
		}
		const uint64_t id = p_font->get_instance_id();
		if (!fonts_in_use_ids.has(id)) {
			fonts_in_use_ids.insert(id);
			fonts_in_use.push_back(p_font);
		}
	}
	// Split inlines: principal box -> the later pieces and the blocks between them. The principal box's border_rect is the
	// union of all of them, as getBoundingClientRect() of such an element.
	HashMap<BoxId, LocalVector<BoxId>> split_groups;
	// What each multicol container did to its content when it placed it in columns (McUndo), by container.
	HashMap<BoxId, LocalVector<McUndo>> mc_undo;
	// Nested multicol containers (McPlan, McNested): the plan a nested container is laid out with, by container, and the nested
	// containers each outer container has a plan for.
	HashMap<BoxId, McPlan> mc_plan;
	HashMap<BoxId, LocalVector<BoxId>> mc_planned;
	HashMap<BoxId, McNested> mc_nested;
	// Some box is position: sticky, so scrolling moves boxes (LayoutEngine::apply_sticky_offsets()).
	bool has_sticky = false;
	// The position: sticky boxes (ascending box ids), made by the full build and added to by an incremental rebuild: the passes that move them
	// look at this list, not at every box. An entry may name a box the rebuild dropped (a dropped box has no style): check before use.
	LocalVector<BoxId> sticky_boxes;
	// Some box is a border-collapse table (made by the last full build): an incremental layout is not taken then, since the collapsed borders
	// are resolved for a whole table from its cells. An incremental rebuild that brings such a table in lays out in full, which sets this again.
	bool has_collapsed_tables = false;
	// content-visibility: auto boxes. An element with it has its contents laid out (and painted) only while it is relevant to the user:
	// HtmlView decides after each layout and scroll (view/html_view_content_visibility.cpp) and lists the nodes here; layout reads the set.
	// Both outlive clear() (a full layout rebuilds the boxes, not what the user has seen) and go with reset_content_visibility().
	HashSet<NodeId> cv_relevant;
	// contain-intrinsic-size: auto: the content box size an element with it had when it was last laid out with its contents.
	HashMap<NodeId, Vector2> cv_remembered;
	LocalVector<BoxId> cv_boxes; // the boxes of the last layout with content-visibility: auto, hidden or an auto contain-intrinsic-size
	bool has_skipped = false; // some box skipped its contents in the last layout
	bool has_cv_auto = false; // some box of the last layout has content-visibility: auto
	void reset_content_visibility() {
		cv_relevant.clear();
		cv_remembered.clear();
		cv_boxes.clear();
		has_skipped = false;
		has_cv_auto = false;
	}
	// The boxes that are scroll containers (what overflow clips and scrolls), found by the last layout, the document's box 0 not among them.
	LocalVector<BoxId> scroll_containers;
	// The last layout pass laid out the regions in last_regions and nothing else (the page around them is what the pass before left): what
	// follows a layout (the content-visibility boxes) looks at the regions only. Reset by every pass.
	bool last_layout_regional = false;
	LocalVector<BoxId> last_regions;
	// A confined region layout settles the scrollable overflow of the regions and the boxes above them only (FlowCtx::finish_regions());
	// false: the whole page every time (tests: what the regions must give the same answers as).
	bool regional_overflow = true;
	uint8_t overflow_frame = 0; // the frame and the viewport the document's overflow was last settled in (FlowCtx::settle_document_overflow())
	// Boxes changed, moved, resized, or rebuilt since the last display list consumed this damage list.
	LayoutDamage damage;

	// Incremental layout (perf package): what the last full or incremental layout was computed from. layout() lays out
	// only the dirty regions when none of it changed; clear() resets it.
	// Some box is vertical, or ruby: the layout works in frames (layout/layout_frame.h) and is not incremental. Set by the layout, cleared with the tree.
	bool has_flows = false;
	bool has_columns = false; // a multicol container was laid out in this tree since it was cleared: only then is a box looked for inside one
	// The physical style seen from a frame (key: style pointer + frame), made by relabel_style(). The copies are owned by anonymous_styles.
	HashMap<uint64_t, const ComputedStyle *> frame_views;
	bool incremental_enabled = false; // Opt in: the owner of the tree promises to clear DIRTY_LAYOUT_SELF after each layout() and to reset `retained` when it forces a full layout.
	bool soft_regions_enabled = true; // An incremental layout may stop at a box whose size comes from its content when it comes out the size it was (task 623). Kept by clear(), like incremental_enabled; the tests turn it off to count what it saves.
	bool pass_memo_enabled = true; // A layout from scratch answers a box laid out twice with the same inputs from its first layout in the pass (task 672, LayoutEngine::pass_memo). Kept by clear(); the tests turn it off for a control run.
	bool region_cache_enabled = true; // An incremental layout of a region of a fixed size answers the boxes inside it that did not change from the layout cache (task 698). Kept by clear(); the tests turn it off to count what it saves.
	bool keep_geometry_enabled = true; // An element whose geometry alone changed keeps its boxes (task 696). Kept by clear(); the tests turn it off for a control run.
	bool batch_children_enabled = true; // Several children that come, go or change under one parent are each handled alone (task 696). Kept by clear(); the tests turn it off for a control run.
	bool white_space_skip_enabled = true; // White space the fix-up would drop gets no box (task 697). Kept by clear(); the tests turn it off for a control run.
	bool retained = false;
	uint64_t retained_epoch = 0; // StylePool::epoch() at the time: the boxes' style pointers are good while it is the same
	// Which of StyleResult::moves this tree has re-pointed its boxes for (absolute numbers), and the pool epoch they were counted in.
	uint64_t style_move_cursor = 0;
	uint64_t style_sync_epoch = 0;
	Vector2 retained_viewport;
	uint32_t incremental_bails[INCREMENTAL_BAIL_COUNT] = {}; // Statistics: the layouts that gave up the incremental path, by reason (IncrementalBail). Not reset by clear().
	uint32_t incremental_layouts = 0; // Statistics: layouts that took the incremental path / the full one. Not reset by clear().
	uint32_t full_layouts = 0;
	mutable uint32_t hit_test_count = 0; // Statistics (task 705): hit_test() calls, and rebuilds of hit_special. Not reset by clear().
	mutable uint32_t hit_special_rebuilds = 0;
	uint32_t region_layouts = 0; // Statistics: confined regions laid out alone by incremental layouts (the page around them kept). Not reset by clear().
	uint32_t region_cache_layouts = 0; // ... of which regions of a fixed size laid out with the layout cache on, so that only the chain to the change was laid out again (task 698). Not reset by clear().
	uint32_t soft_region_layouts = 0; // ... of which regions whose size comes from their content: laid out again, found the same size, intrinsic widths and baselines, and nothing above was touched (task 623). Not reset by clear().
	uint32_t soft_region_climbs = 0; // Statistics: such a region that came out another size, so the layout went on to the box above. Not reset by clear().
	uint32_t dead_boxes = 0; // Slots of boxes dropped by incremental rebuilds; a full layout compacts them.
	uint32_t text_patches = 0; // Statistics: texts swapped in their line without a layout (FlowCtx::patch_text()). Not reset by clear().
	uint32_t grow_patches = 0; // The same for the items of a flex row that share its free space in another way (patch_grow()).
	uint32_t width_patches = 0; // Statistics: boxes a script gave another width with nothing laid out (patch_width()). Not reset by clear().
	uint32_t transform_patches = 0; // boxes that got or lost a transform with nothing below them placed by it: no layout
	uint32_t positioned_regions = 0; // absolutely positioned boxes laid out alone
	uint32_t reused_boxes = 0; // boxes rebuilt by partial layouts that kept the ids of the boxes they replaced
	uint32_t renewed_boxes = 0; // boxes of empty elements made new where they were, not taken out and built (FlowCtx::renew_empty_child())
	uint32_t child_rebuilds = 0; // Statistics: owners whose changed children were rebuilt alone / all of whose children were rebuilt. Not reset by clear().
	uint32_t owner_rebuilds = 0;
	uint32_t overflow_boxes = 0; // Statistics: boxes whose overflow the last layout worked out (a subtree the cache kept is not walked again, so this is far below the box count)
	uint32_t shift_calls = 0; // Statistics: shift_subtree() calls that moved something, and the boxes they visited (placing a box walks everything in it). Not reset by clear().
	uint32_t shift_boxes = 0;
	uint32_t blocks_laid_out = 0; // Statistics: boxes whose own layout ran (block, flex, grid and replaced boxes the cache did not answer for). Not reset by clear().
	uint32_t child_kind_counts[3] = { 0, 0, 0 }; // ... of which children replaced, removed (display: none) and inserted (shown)
	// Box tree work (tasks 696 and 697), counted where the boxes are made so that a change that makes fewer shows as a smaller number. None is reset by clear().
	uint64_t boxes_built_total = 0; // boxes made by add_box(), by a full build and by every rebuild of an owner's or a child's boxes
	uint64_t boxes_dropped_total = 0; // boxes the builder made and then left out of their parent's list (drop_box())
	uint64_t white_space_skipped_total = 0; // white space between tags that got no box at all (task 697)
	uint32_t geometry_keeps = 0; // children whose boxes were kept, with their layout dropped, because only their geometry changed (task 696)
	uint32_t child_batches = 0; // owners whose several changed children (more than one added, removed or changed) were rebuilt together, each alone (task 696)
	// CSS counters (layout/css_counters.h) depend on everything before an element in document order, which a rebuild of one
	// subtree cannot know: a document that sets counters itself, or numbers a list item outside a list, lays out in full.
	// A page with author counters is laid out in part when `counter_states` holds the counters at every element (task 745): see CounterStates.
	bool counters_author = false;
	bool counters_exotic = false;
	CounterStates *counter_states = nullptr;
	bool counter_states_usable() const { return counter_states && counter_states->complete; }
	// The counters are known at every element (counters of the page's own), or at the lists and their items (a page with no counters of its own).
	bool counters_tracked() const { return counter_states_usable() && (counters_author || counter_states->lists_only); }

	BoxId root() const { return boxes.size() > 1 ? 1 : INVALID_BOX; }
	// Re-points the boxes of the elements whose style moved to another slot since the last call (StyleResult::moves): a box holds its
	// style's address, and an element that left a slot it shared does not keep it. Cheap when nothing moved. A tree that missed moves
	// (the log was dropped) cannot say what changed: it is made to lay out in full.
	void sync_styles(const Dom &p_dom, const struct StyleResult &p_styles);
	void clear(); // frees shaped text RIDs and anonymous styles
	~LayoutTree() {
		clear();
		if (counter_states) {
			memdelete(counter_states);
		}
		if (anchor_reuse_state) {
			memdelete(anchor_reuse_state);
		}
	}

	// Topmost box under the point, honouring stacking order, clips, pointer-events. p_style_stamp names the state of the styles hit testing
	// prunes by (StyleEngine::get_hit_stamp()): the children a hit test may leave out depend on which boxes have a transform, are fixed or
	// sticky, and a style can gain one without a layout. It moves only then, not with every frame of an animation. The tests that build a
	// tree by hand pass none.
	BoxId hit_test(const Vector2 &p_point, uint32_t p_style_stamp = 0) const;
	// Bumped by every layout (it is when each box's hit_ink was settled) and by clear().
	uint32_t layout_stamp = 1;
	bool hit_pruning = true; // false: a hit test visits every child (what the pruning must give the same answers as: the tests flip it)
	// What the pruning knows (layout_tree.cpp): per box, whether the box or something under it has a transform, is fixed or sticky,
	// which makes where it can be hit differ from its ink. Rebuilt when the layout or the styles changed.
	mutable LocalVector<uint8_t> hit_special;
	mutable LocalVector<uint64_t> hit_scratch; // the children a hit test is walking, level by level (kept so a test allocates nothing)
	mutable LocalVector<BoxId> hit_order; // refresh_hit_special()'s walk
	mutable uint32_t hit_key_layout = 0, hit_key_style = 0, hit_key_boxes = 0;
	void refresh_hit_special(uint32_t p_style_stamp) const;
	Dictionary dump(const Dom &p_dom) const; // the parity harness's JSON shape, see DESIGN.md "Layout dump"
};

struct FloatContext; // layout_internal.h (flow): the floats of one block formatting context
struct InlineScratch; // inline_layout.cpp (flow): the arrays the layout of paragraphs and lines reuses
void inline_scratch_free(InlineScratch *p_scratch);

// What the layout needs to know about scrollbars: how much room the bars of a scroll container take. Implemented by the view, which
// knows the project's scrollbar style and styles the ::-webkit-scrollbar parts (view/html_view_scroll.cpp).
class ScrollbarProvider {
public:
	virtual ~ScrollbarProvider() {}
	// The thickness, in px, of the vertical and the horizontal bar of the scroll container p_node (INVALID_NODE: the document, styled by
	// the root element p_style belongs to), whichever of them it ends up needing. 0 when its bars are overlays or it has none.
	virtual void thickness(NodeId p_node, const ComputedStyle &p_style, float &r_vertical, float &r_horizontal) = 0;
};

struct IncrementalRun; // layout_engine.cpp: the steps of layout_incremental()

class LayoutEngine {
	friend struct IncrementalRun;

public:
	LayoutEngine() = default;
	LayoutEngine(const LayoutEngine &) = delete;
	LayoutEngine &operator=(const LayoutEngine &) = delete;
	~LayoutEngine();

private:
	// height_for_width() answers within one layout run (perf): flex and grid ask again and again for the same box and width.
	HashMap<uint64_t, float> height_memo;
	LayoutTree *tree = nullptr;
	const Dom *dom = nullptr;
	const StyleResult *styles = nullptr;

public:
	// The float context of the block formatting context being laid out and where the frame of the box being laid out (its
	// border box's top-left) is in that context's frame; null outside any layout of a block box. Flow package only.
	FloatContext *float_ctx = nullptr;
	Vector2 float_origin;

	// The layout cache (layout_engine.cpp): while an incremental layout runs over the whole page, boxes that did not change
	// are answered from their cached geometry. cache_pass names that layout, block_hit says whether the layout_block() call
	// that just returned kept the cached subtree.
	bool cache_enabled = false;
	// A layout from scratch (nothing kept from before: every entry was stored in this pass) answers a box from its own layout earlier in
	// the same pass when the inputs are the same (task 672: the measuring layout of a flex or grid item and the one at its stretched size
	// ask the boxes below the same thing). No damage, no summaries: only an exact answer of this pass is used.
	bool pass_memo = false;
	uint32_t cache_pass = 0;
	bool block_hit = false;
	LocalVector<BoxId> shift_stack; // FlowCtx::shift_subtree()'s work list, kept so a move allocates nothing
	// The arrays and tables the layout of paragraphs and lines makes room for, kept between layouts so a page laid out again allocates almost
	// none of them (inline_layout.cpp, task 707, TXT-16). Made on the first paragraph.
	InlineScratch *inline_scratch = nullptr;
	InlineScratch &inline_scratch_get();
	LocalVector<BoxId> summary_boxes; // boxes that answered from cache_prev in this layout (must be asked again with cache_cur's inputs)
	struct Step5Hit {
		BoxId box = INVALID_BOX;
		Vector2 pre_pos;
	};
	LocalVector<Step5Hit> step5_hits; // cached subtrees hit during a cached root layout: checked afterwards to see which actually moved
	bool table_cell_cache = false; // layout_table() is laying a cell out the first time: the cell may answer from the layout cache (task 702)

	// Scrollbars that take room (classic and custom ones; overlay bars do not). Null: none do. auto_bars remembers which of the
	// overflow: auto containers needed a vertical (1) or a horizontal (2) bar when they were last laid out, the document under
	// INVALID_NODE: layout reserves the room for them, and settle_scrollbars() changes the answer when the content disagrees.
	ScrollbarProvider *scrollbars = nullptr;
	HashMap<NodeId, uint8_t> auto_bars;
	EdgeSizes scrollbar_edges(const Box &p_box);
	EdgeSizes document_scrollbar_edges(const Dom &p_dom);
	bool settle_scrollbars(LayoutTree &r_tree);
	// The elements whose transform changed (Dom::get_moved_nodes()) reach somewhere else now: the scrollable overflow of the boxes above
	// each is settled again, up to the first that stays as it was. Nothing is laid out. r_scrolls takes the boxes whose scroll range is
	// another one now. True when an automatic scrollbar has to come or go for it, which takes a layout from scratch. Takes the sticky
	// offsets off: apply_sticky_offsets() has to follow, as it does after a layout.
	bool refresh_moved_overflow(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree, LocalVector<BoxId> &r_scrolls);
	// Anchored boxes follow the scroll of the containers their anchors are in: once the scroll offsets are known (or have changed),
	// lays them out again against where the anchors are drawn (anchor_layout.cpp).
	void reposition_anchored(const Dom &p_dom, const StyleResult &p_styles, LayoutTree &r_tree);

	// The document's own path: relative <img src> resolve against it (as paint does), so layout can read an image's natural size.
	String base_path;
	const class ResourceGate *gate = nullptr; // the paths and image sizes the page may use (dom/html_limits.h); null: anything
	const class MediaProvider *media = nullptr; // sizes of <canvas> and <video> content (layout/media_provider.h); null: the default 300x150
	const struct MediaEnvironment *media_env = nullptr; // the viewport and device pixel ratio an <img>'s srcset and sizes are chosen for (layout/image_source.h); null: 1280x720 at 1

	// Full pipeline: (re)build the box tree from the DOM and styles, then lay out in a viewport of p_viewport px.
	void layout(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree);
	// The min-content width of the page worked out from its boxes alone: the box tree is made as layout() makes it, and nothing is laid out.
	// The number is the one min_content_width() gives the root after layout(). False (nothing set) for a page with vertical flows, whose
	// boxes need their frames' layout: the caller lays it out. Leaves the tree needing a full layout (task 701).
	bool measure_min_content_width(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree, float &r_width);
	void layout_pass(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree);

	// The incremental part of layout() (layout_engine.cpp): lays out only the regions the DOM's DIRTY_LAYOUT_SELF bits point
	// at. Returns false, leaving the tree to be rebuilt, when it cannot be sure the result equals a full layout.
	// position: sticky (sticky_layout.cpp): moves every sticky box to where the current scroll offsets put it, relative to its
	// nearest scroll container and bounded by its containing block. The view calls it after layout and whenever a scroll
	// offset changes; boxes keep their static position plus Box::sticky_shift.
	void apply_sticky_offsets(const Dom &p_dom, const StyleResult &p_styles, LayoutTree &r_tree);
	void undo_sticky_offsets(LayoutTree &r_tree, bool p_record_damage = true); // (sticky_layout.cpp) the offsets of the last apply_sticky_offsets() taken off again
	bool layout_incremental(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree);

	// Points the engine at a tree, DOM and styles without running the pipeline (hand-built trees in tests, embedders that
	// build their own boxes). layout() does this itself.
	void attach(LayoutTree &p_tree, const Dom &p_dom, const StyleResult &p_styles) {
		tree = &p_tree;
		dom = &p_dom;
		p_tree.dom = &p_dom;
		p_tree.styles = &p_styles;
		styles = &p_styles;
	}

	// ---- Shared, implemented in layout_engine.cpp (flow) ----
	LayoutTree &get_tree() { return *tree; }
	const Dom &get_dom() const { return *dom; }
	const StyleResult &get_styles() const { return *styles; }
	Box &box(BoxId p_box) { return tree->boxes[p_box]; }
	// Lays out p_box (any type) given its containing block's content width/height (-1 = indefinite) and the available
	// space; sets its size and its children's positions relative to... view space. The caller positions p_box afterwards
	// with move_box(); a box's descendants move with it.
	// p_origin_frame: the caller has put the box's top-left at the origin and will move_box() it into place without reading
	// its position first (block flow does); a cached subtree is then left where it is and move_box() accounts for that.
	void layout_box(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height, bool p_origin_frame = false);
	// A flex item that was laid out at its used width and an auto height (the measuring layout) and is now given a height (stretch, or
	// the line's cross size): when nothing inside can read that height, the box only gets taller and its contents stay where they are, so
	// the second layout is not run (task 621: each level of a nested row, card, row laid its contents out twice). Returns false when
	// the box or what is below it could depend on the height (the caller then lays it out as before); it has then changed nothing.
	bool retarget_item_height(BoxId p_box, float p_width, float p_height, float p_cb_width, float p_cb_height);
	// layout_box() of a box whose flow is not the one its parent is laid out in (layout_frame.cpp): it is laid out in its own frame and
	// the result turned into the parent's. The parent's inputs and outputs are in the parent's frame.
	void layout_cross(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height, bool p_origin_frame);
	Vector2 phys_viewport; // the viewport as the page has it (tree.viewport_* are in the frame of the initial containing block while it is laid out)
	void move_box(BoxId p_box, const Vector2 &p_delta); // translates a laid-out box and everything in it
	float min_content_width(BoxId p_box); // border-box, cached
	float max_content_width(BoxId p_box);
	// Whether no box of the laid-out tree can read the height of the initial containing block: the page lays out the same at any viewport
	// height (the layout cache's own reads_cb_height() for each block box, and nothing but static, auto-height, non-table boxes qualifies).
	// False when unsure (quirks mode, vertical flows, a box without a style). The view's minimum height from the layout it just made (task 701).
	bool layout_ignores_viewport_height(LayoutTree &r_tree);
	// Height for a given border-box width (used by flex/grid for content-based heights): lays the box out at that width.
	float height_for_width(BoxId p_box, float p_border_box_width);
	// Resolves margin/border/padding into the box's EdgeSizes (percentages of the containing block width).
	void resolve_box_edges(BoxId p_box, float p_cb_width);
	// Applies min/max-width/height and box-sizing: converts a used width/height of the given kind into a border-box size.
	float clamp_width(BoxId p_box, float p_border_box_width, float p_cb_width);
	// p_content_border_height: the box's auto height (content and edges), what `size` is in a min-height or max-height calc-size() of a
	// keyword; -1 where the caller has none (such a min-height or max-height then does nothing, as the keyword alone does).
	float clamp_height(BoxId p_box, float p_border_box_height, float p_cb_height, float p_content_border_height = -1.0f);
	// A width, height, min or max with a calc-size() on a keyword (Length::calc on a kind that is not FIXED): the border box size it comes to,
	// when p_border_size is the border box size the keyword gave (`size` is that size in the box CSS sizes the property by, the border box with
	// border-box sizing, the content box without) and p_bp the padding and borders. Percentages are of p_cb.
	static float apply_calc_size(const Length &p_length, float p_border_size, float p_bp, bool p_border_box, float p_cb);
	float content_to_border_width(BoxId p_box, float p_content_width);
	float content_to_border_height(BoxId p_box, float p_content_height);

	// ---- Per formatting context ----
	void build_box_tree(); // box_tree.cpp (flow)
	void layout_block_container(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height); // block_layout.cpp (flow)
	void layout_inline_content(BoxId p_ifc_root, float p_content_width, float p_content_height = -1.0f); // inline_layout.cpp (flow): fills lines/fragments
	float inline_min_content(BoxId p_ifc_root); // inline_layout.cpp
	float inline_max_content(BoxId p_ifc_root);
	void layout_positioned_descendants(BoxId p_containing_block); // positioned_layout.cpp (flow): abs/fixed/relative
	void layout_flex_container(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height); // flex_layout.cpp (flexgrid)
	float flex_intrinsic_width(BoxId p_box, bool p_max); // flex_layout.cpp
	void layout_grid_container(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height); // grid_layout.cpp (flexgrid)
	float grid_intrinsic_width(BoxId p_box, bool p_max, float *r_other = nullptr); // grid_layout.cpp (r_other: the other mode's width from the same set-up, when asked for)
	void layout_replaced(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height); // block_layout.cpp (flow)
	// content-visibility and contain-intrinsic-size. cv_is_skipped: the box's contents are skipped (hidden, or auto and not in
	// LayoutTree::cv_relevant). size_axes: the axes with size containment (the style's: container-type, hidden; both while an auto box
	// skips). contain_intrinsic: the content box size of such an axis, from contain-intrinsic-size (auto: the last remembered size);
	// inline is the box's own inline axis (its width unless its writing mode is vertical).
	bool cv_is_skipped(BoxId p_box);
	uint8_t size_axes(BoxId p_box);
	float contain_intrinsic(BoxId p_box, bool p_inline_axis);
	// content-visibility: a box whose contents were skipped (Box::contents_skipped) has its descendants laid out now, in place, for a
	// geometry query (getBoundingClientRect, scrolling to something inside): the box itself keeps the size it has, and its descendants
	// get real geometry, still not painted (Box::contents_forced). False when there is nothing to do (the box did not skip, or already did
	// this). The next layout of the box drops the result.
	void collect_content_visibility(LayoutTree &r_tree, const LocalVector<BoxId> *p_regions = nullptr); // after a layout: LayoutTree::cv_boxes, cv_remembered, has_skipped (p_regions: only the boxes in those regions were laid out)
	bool layout_skipped_contents(const Dom &p_dom, const StyleResult &p_styles, LayoutTree &r_tree, BoxId p_box);
};

// Font resolution shared by layout (shaping) and paint: maps a computed style to a Godot Font (system fonts for
// generic families, @font-face FontFiles registered by the view). layout/font_resolver.cpp (flow).
class FontResolver {
public:
	// p_ranges is the face's unicode-range as (first, last) code point pairs; empty is every character. Faces of one family with
	// the same weight and style form one composite face (CSS Fonts 4 section 4.5): each character comes from the face that
	// covers it, the one declared last when several do.
	static void register_font_face(const String &p_family, int p_weight, FontStyle p_style, const Ref<Font> &p_font, const Vector<Vector2i> &p_ranges = Vector<Vector2i>());
	// Forgets the registered faces. What was resolved against the faces that were registered stays with that list (a list is named by
	// its registrations: get_face_list()), for a view whose faces they are to put back (activate_face_list()). The MSDF twins of faces still
	// alive stay (see the definition), unless p_release_twins: the shutdown and the tests that count them, which let everything go.
	static void clear_font_faces(bool p_release_twins = false);
	// A number that names the faces in force (what the registrations since the last clear_font_faces() add up to). A view notes it after
	// it registered its @font-face rules, and puts them back before it measures or draws, because the list in force is whichever view
	// registered last (task 708, TXT-13).
	static uint64_t get_face_list();
	// Makes the list a view noted the one in force again, with the fonts that were resolved against it. False when it has been let go (more
	// lists than the resolver keeps): the view registers its faces again.
	static bool activate_face_list(uint64_t p_list);
	// A view holds a list while it uses it: what is resolved against a list nobody holds is let go when another list takes its place.
	static void retain_face_list(uint64_t p_list);
	static void release_face_list(uint64_t p_list);
	// Changes whenever the system fonts are switched on or off: the fonts that a face of a page was set up for (no system fallback) are
	// not reused after.
	static uint32_t get_system_fonts_serial();
	// font-display's block period (view/html_font_display.cpp): while a family is blocked, text whose first family it is is laid out with
	// the fallback font and not drawn. Counted, so two views waiting for one family release it one by one.
	static void block_family(const String &p_family, bool p_blocked);
	// The families are every view's, so a view that waits for one hides its text in all of them. Each view that was drawn meanwhile draws
	// that text again when the serial moves: the families released since the serial it saw last.
	static uint32_t get_release_serial();
	static void get_families_released_since(uint32_t p_serial, Vector<String> &r_families);
	static bool is_first_family_blocked(const ComputedStyle &p_style);
	// Splits p_text where the face that draws it changes, for a style whose families have unicode-range faces: runs of [start, end)
	// with the font chain of each. False (and r_runs untouched) when none does, which is every page without unicode-range: the
	// caller then uses resolve() for the whole text.
	struct UnicodeRun {
		int start = 0;
		int end = 0;
		Ref<Font> font;
	};
	static bool split_by_unicode_range(const ComputedStyle &p_style, const String &p_text, Vector<UnicodeRun> &r_runs);
	// A key for what split_by_unicode_range() would split by, for a paragraph cache signature: 0 when no family of the style has a
	// unicode-range face, else a hash of those families' faces (weight, style, ranges and the font itself).
	static uint64_t unicode_range_key(const ComputedStyle &p_style);
	// The chain that draws p_char: resolve() with the faces whose unicode-range lacks it left out.
	static Ref<Font> resolve_for_char(const ComputedStyle &p_style, char32_t p_char);
	// Whether a font of a chain is one of the page's own @font-face files (its name and style name are a registered face's): what DevTools
	// calls a custom font. Looked up on request only.
	static bool is_face_font(RID p_font_rid);
	// Parses a unicode-range descriptor (`U+26`, `U+0-7F`, `U+4??`, comma separated) into code point pairs. False when invalid.
	static bool parse_unicode_range(const String &p_text, Vector<Vector2i> &r_ranges);
	static Ref<Font> resolve(const ComputedStyle &p_style);
	// Fallback faces for glyphs the page's fonts lack (CJK, Arabic, Hebrew, Thai, the Indic scripts ...): p_language "" is the
	// general list, `ja`, `zh-hans`, `zh-hant`, `ko` ... the faces to try first for text in that language. Replaces what the
	// project settings `html_ui/text/fallback_fonts` and `html_ui/text/fallback_fonts_by_language` gave for it.
	static void set_fallback_fonts(const Vector<Ref<Font>> &p_fonts, const String &p_language = String());
	static void clear_fallback_fonts();
	// Module shutdown: drops every font reference the resolver holds (faces, caches, twins, copies, fallback and built-in faces),
	// which its never-destroyed state would otherwise keep past the engine's own teardown (leaked fonts, FontAdvanced RIDs).
	static void release_all();
	// The colour emoji face (`html_ui/text/emoji_font`): tried after every other fallback face, and the only one the TextServer
	// takes for an emoji presentation run besides the platform's own emoji font. An empty reference forgets it.
	static void set_emoji_font(const Ref<Font> &p_font);
	// Whether an emoji face is built in (the html_ui_emoji_font build option); it is the emoji face until a project or set_emoji_font() names another.
	static bool has_builtin_emoji_font();
	// Whether the platform's fonts are in use (`html_ui/text/system_fonts`, true by default; always false where the platform has
	// none, as in a web export): generic and installed families, and the TextServer's per-glyph system fallback.
	static void set_system_fonts_enabled(bool p_enabled);
	static bool is_system_fonts_enabled();

	// MSDF text (paint/text_rendering.h). Layout always measures with the bitmap fonts of resolve(); only painting draws from
	// the MSDF ones, with the same glyph indices and (within rounding) the same advances. Every face has a twin of itself with
	// MSDF glyphs, made once and kept as long as the face lives (clear_font_faces() prunes the twins of faces that are gone).
	static constexpr int MSDF_SOURCE_SIZE = 48; // px the glyphs are rasterised at; they scale from there
	static constexpr int MSDF_PIXEL_RANGE = 16; // px of distance field around each glyph at that size
	// The font chain resolve() gives, with every face replaced by its MSDF twin. Also registers the pairs of RIDs
	// msdf_twin_rid() answers from. Null when the text server has no MSDF support.
	static Ref<Font> resolve_msdf(const ComputedStyle &p_style);
	// The RID of a font in the chain of resolve_msdf() that draws the glyphs of p_font_rid (a bitmap font RID of a shaped glyph),
	// or an invalid RID when resolve_msdf() has not seen that font (draw it as a bitmap then).
	static RID msdf_twin_rid(RID p_font_rid);
	// The twin of one face (the face itself when it cannot have one), and how many faces have one.
	static Ref<Font> get_msdf_twin(const Ref<Font> &p_font);
	static int get_msdf_twin_count();
};

// The style of the initial containing block, the same for every layout tree (it inherits from nothing and nothing writes to it): one for the
// module rather than 6 KB in each tree, and in each measuring tree of a view (task 738). Freed by release_shared_icb_style() at shutdown.
const ComputedStyle *shared_icb_style();
void release_shared_icb_style();

} // namespace HtmlUI
