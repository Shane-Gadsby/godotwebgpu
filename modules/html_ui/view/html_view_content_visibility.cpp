/**************************************************************************/
/*  html_view_content_visibility.cpp                                      */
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

#include "html_view.h"

using namespace HtmlUI;

// content-visibility: auto. An element with it has its contents laid out and painted only while it is relevant to the user (CSS
// Containment 2): on screen (the part of the page that can be seen, widened by a viewport and a half on every side, which is what
// Chrome 159 uses), or with the focus, a top layer element or a fragment target inside. The layout skips the contents of an auto
// box that is not in LayoutTree::cv_relevant (layout/layout_engine.cpp, Box::contents_skipped); this decides that set from where the
// boxes are, and lays out again for the boxes whose answer changed. It is the engine's counterpart of the intersection observer
// Chrome runs for the same purpose, and runs synchronously: unlocking a box changes its size and moves what follows, so it goes round
// again until nothing more becomes relevant.

namespace {

// How far beyond the viewport (as a fraction of its size, on each axis) an element still counts as on screen. Measured in Chrome 159:
// 150 percent, and the scrollport of a scroll container inside is widened by the same distance (the viewport's), not by its own size.
const float CV_MARGIN = 1.5f;
const int CV_JUDGE_PASSES = 3; // judgements in full (what is relevant may stop being) before the ones that only add
const int CV_MAX_PASSES = 8;

// The chain of boxes that hold a box. Nearly always a handful, so the first of them live on the stack: this runs for every Lottie that has
// a new picture, and for every box a pass judges.
struct BoxChain {
	static constexpr uint32_t INLINE_COUNT = 48;
	BoxId ids[INLINE_COUNT];
	uint32_t count = 0;
	LocalVector<BoxId> more;
	void push_back(BoxId p_id) {
		if (count < INLINE_COUNT) {
			ids[count] = p_id;
		} else {
			more.push_back(p_id);
		}
		count++;
	}
	uint32_t size() const { return count; }
	BoxId operator[](uint32_t p_index) const { return p_index < INLINE_COUNT ? ids[p_index] : more[p_index - INLINE_COUNT]; }
};

} // namespace

// Whether the box is, or is near enough to, a part of the page that can be seen: its border box moved by the scroll of every container
// that holds it and cut by their clips, then against the viewport, all widened by p_margin. "Holds" follows containing blocks, as clips
// and scrolling do: an absolutely positioned box is held by its containing block, not by the boxes between. A box that moves by something
// else (a transform, position: sticky, the top layer) is taken as on screen: never skipped, which is always correct.
bool HtmlView::_cv_on_screen(BoxId p_box, const Vector2 &p_margin) const {
	// The chain of boxes that hold it: the containing block of a positioned box, the parent of the others.
	BoxChain chain;
	chain.push_back(p_box);
	bool fixed = false; // held by the viewport itself: the document's scroll does not move it
	for (BoxId cur = p_box; chain.size() < 4096;) {
		const Box &cb = layout_tree.boxes[cur];
		const ComputedStyle *st = cb.style;
		BoxId next = cb.parent;
		if (st && cb.type != BOX_TEXT) {
			if (st->has_transform_family() || st->position == POSITION_STICKY || cb.top_layer) {
				return true;
			}
			if (st->position == POSITION_FIXED) {
				fixed = true;
			}
			if ((st->position == POSITION_ABSOLUTE || st->position == POSITION_FIXED) && cb.containing_block != INVALID_BOX) {
				next = cb.containing_block;
			}
		}
		if (next == INVALID_BOX || next == 0) {
			break;
		}
		chain.push_back(next);
		cur = next;
	}
	Rect2 r = layout_tree.boxes[p_box].border_rect.grow_individual(0.5f, 0.5f, 0.5f, 0.5f); // a box with no area still counts where it touches
	for (uint32_t i = 1; i < chain.size(); i++) {
		const Box &hb = layout_tree.boxes[chain[i]];
		if (hb.style && hb.type != BOX_INLINE && !hb.anonymous && hb.type != BOX_TEXT && (hb.style->overflow_x != OVERFLOW_VISIBLE || hb.style->overflow_y != OVERFLOW_VISIBLE)) {
			if (hb.style->is_scroll_container()) {
				r.position -= hb.scroll_position();
			}
			const Rect2 clip = hb.padding_rect().grow_individual(p_margin.x, p_margin.y, p_margin.x, p_margin.y);
			if (!clip.intersects(r, true)) {
				return false;
			}
			r = r.intersection(clip);
		}
	}
	if (!fixed) {
		r.position -= layout_tree.boxes[0].scroll_offset;
	}
	const Rect2 view = Rect2(Vector2(), get_size()).grow_individual(p_margin.x, p_margin.y, p_margin.x, p_margin.y);
	return view.intersects(r, true);
}

// Decides which content-visibility: auto elements are relevant now and marks the ones that changed for layout. p_only_add: nothing
// that is relevant stops being (a pass after the first of an update: a box that moved away because another grew is judged by the next).
bool HtmlView::_sync_content_visibility(bool p_only_add) {
	if (!layout_tree.has_cv_auto) {
		if (!layout_tree.cv_relevant.is_empty()) {
			layout_tree.cv_relevant.clear();
		}
		return false;
	}
	const Vector2 margin = get_size() * CV_MARGIN;
	// What is relevant whatever is on screen: the ancestors of the focused element and of what is in the top layer.
	HashSet<NodeId> pinned;
	if (_alive(focused)) {
		for (NodeId n = focused.id; n != INVALID_NODE && dom.is_alive(n); n = dom.get(n).parent) {
			pinned.insert(n);
		}
	}
	for (const NodeId top : dom.get_top_layer()) {
		for (NodeId n = top; n != INVALID_NODE && dom.is_alive(n); n = dom.get(n).parent) {
			pinned.insert(n);
		}
	}
	if (cv_pinned != INVALID_NODE && dom.is_alive(cv_pinned)) {
		for (NodeId n = cv_pinned; n != INVALID_NODE && dom.is_alive(n); n = dom.get(n).parent) {
			pinned.insert(n); // what a fragment link or a scroll to an element went to: it stays shown
		}
	}
	HashSet<NodeId> now;
	if (p_only_add) {
		now = layout_tree.cv_relevant;
	}
	for (const BoxId id : layout_tree.cv_boxes) {
		const Box &bx = layout_tree.boxes[id];
		if (!bx.style || bx.style->used_content_visibility() != CONTENT_VISIBILITY_AUTO || bx.node == INVALID_NODE || bx.pseudo != PSEUDO_ELEMENT_NONE) {
			continue;
		}
		if (pinned.has(bx.node) || _cv_on_screen(id, margin)) {
			now.insert(bx.node);
		}
	}
	bool changed = false;
	for (const NodeId n : now) {
		if (!layout_tree.cv_relevant.has(n)) {
			changed = true;
			if (dom.is_alive(n)) {
				dom.mark_dirty(n, DIRTY_LAYOUT);
			}
		}
	}
	for (const NodeId n : layout_tree.cv_relevant) {
		if (!now.has(n)) {
			// Only the elements this pass looked at can stop being relevant: one under a skipped box was not looked at, and goes with it.
			changed = true;
			if (dom.is_alive(n)) {
				dom.mark_dirty(n, DIRTY_LAYOUT);
			}
		}
	}
	if (changed) {
		layout_tree.cv_relevant = now;
	}
	return changed;
}

// Runs after a layout, and after a scroll or a focus change: lays out again for every box whose relevance changed, until it settles.
// True when it laid out again.
bool HtmlView::_content_visibility_pass(const Size2 &p_size, bool p_layout_ran) {
	if (!layout_tree.has_cv_auto && layout_tree.cv_relevant.is_empty()) {
		return false;
	}
	if (!p_layout_ran) {
		// No layout since the last look: only a scroll, a resize or a change of focus can change the answer.
		uint64_t sig = hash_murmur3_one_float(document_scroll.x);
		sig = hash_murmur3_one_float(document_scroll.y, (uint32_t)sig);
		sig = hash_murmur3_one_float(p_size.x, (uint32_t)sig);
		sig = hash_murmur3_one_float(p_size.y, (uint32_t)sig);
		sig = hash_murmur3_one_32((uint32_t)(focused.id), (uint32_t)sig);
		sig = hash_murmur3_one_32((uint32_t)(cv_pinned), (uint32_t)sig);
		sig = hash_murmur3_one_32(dom.get_top_layer().size(), (uint32_t)sig);
		for (const BoxId id : layout_tree.scroll_containers) {
			const Vector2 s = layout_tree.boxes[id].scroll_offset;
			sig = hash_murmur3_one_float(s.x, (uint32_t)sig);
			sig = hash_murmur3_one_float(s.y, (uint32_t)sig);
		}
		if (sig == cv_signature) {
			return false;
		}
		cv_signature = (uint32_t)sig;
	}
	// Judge in full a few times, as the intersection observer does frame after frame: what opened can push a box that was on screen away
	// (the rows of a long list that all open at once, being taller than their intrinsic size), and the next look closes it again. Then
	// only add: that always ends, and leaves nothing on screen skipped.
	bool relaid = false;
	for (int pass = 0; pass < CV_JUDGE_PASSES; pass++) {
		if (!_sync_content_visibility(false)) {
			break;
		}
		layout_engine.layout(dom, style_result, p_size, layout_tree);
		_apply_scroll_offsets();
		relaid = true;
	}
	for (int pass = 0; _sync_content_visibility(true); pass++) {
		if (pass >= CV_MAX_PASSES) {
			cv_signature = 0; // not settled: judge again at the next update rather than loop here
			queue_update();
			break;
		}
		layout_engine.layout(dom, style_result, p_size, layout_tree);
		_apply_scroll_offsets();
		relaid = true;
	}
	return relaid;
}

// A geometry query (getBoundingClientRect, scrolling to an element) about something inside skipped contents: Chrome lays those out
// for the query. So do we, in place; the box keeps its size and its contents stay unpainted.
void HtmlView::_force_geometry(NodeId p_node) {
	if (!layout_tree.has_skipped) {
		return;
	}
	NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(p_node);
	if (!it) {
		return;
	}
	// The outermost box above it that skips (a skipped box inside a skipped box was not laid out either, and goes with the outer one).
	BoxId outer = INVALID_BOX;
	for (BoxId a = layout_tree.boxes[it->value].parent; a != INVALID_BOX; a = layout_tree.boxes[a].parent) {
		if (layout_tree.boxes[a].contents_skipped && !layout_tree.boxes[a].contents_forced) {
			outer = a;
		} else if (layout_tree.boxes[a].contents_forced) {
			break;
		}
	}
	// Outermost first, then the ones inside it that the node is in.
	while (outer != INVALID_BOX) {
		layout_engine.layout_skipped_contents(dom, style_result, layout_tree, outer);
		BoxId inner = INVALID_BOX;
		for (BoxId a = layout_tree.boxes[it->value].parent; a != INVALID_BOX && a != outer; a = layout_tree.boxes[a].parent) {
			if (layout_tree.boxes[a].contents_skipped && !layout_tree.boxes[a].contents_forced) {
				inner = a;
			}
		}
		outer = inner;
	}
}
