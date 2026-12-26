/**************************************************************************/
/*  html_view_scroll_keep.cpp                                             */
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

#include "../dom/html_fixed_work.h"

using namespace HtmlUI;

// Scroll anchoring (`overflow-anchor`, on by default as in Chrome) and `-godot-scroll-follow: end` (task 638). Both move a container's
// scroll offset while a layout is applied (HtmlView::_apply_scroll_offsets()), and both only on the vertical axis:
//
// - Following: a container with `-godot-scroll-follow: end` is pinned to its end. The offset the pass left is remembered; a different
//   one at the next pass was set by the user (wheel, keys, the bar's thumb, a touch) or a script, and the container stays where that
//   put it unless it is at the end, which pins it again. Following wins over anchoring while the container is pinned.
// - Anchoring: before a layout (_scroll_keep_arm(), for the containers that are scrolled away from their start) the first box in view
//   is chosen, descending into one that is only partly in view, and where its top is in the container's content is noted. After the
//   layout the offset moves by how far that top moved, so content that grows or shrinks above what is being read does not move it.
//   `overflow-anchor: none` on the container, or on a box, takes it out.
//
// The nodes the layout moved get a `scroll` event after the update (_fire_layout_scrolls()), as they do in a browser.

namespace {

const float KEEP_EPSILON = 0.01f;
const float START_EPSILON = 0.5f; // a container at its start is not anchored (nothing is above what is read)
const int MAX_DESCENT = 64;

} // namespace

// A box that can be the anchor, or hold it: in flow, laid out, not opted out. (Anonymous boxes only hold.)
static bool anchor_ok(const Box &p_box, const ComputedStyle *p_style) {
	if (!p_style || p_box.position_hidden || p_box.top_layer) {
		return false;
	}
	if (p_style->scroll_anchor().overflow_anchor != 0) {
		return false;
	}
	const Position position = p_style->position;
	return position != POSITION_ABSOLUTE && position != POSITION_FIXED && position != POSITION_STICKY;
}

// A box's style while arming, which runs between the style pass and the layout. A full restyle has freed the pool the last
// layout's boxes point into (retained_epoch is another pool's), so the style is asked for by node then. Never b.style directly.
const ComputedStyle *HtmlView::_scroll_box_style(const Box &p_box) const {
	if (layout_tree.retained_epoch == style_result.styles.epoch()) {
		return p_box.style;
	}
	return p_box.node != INVALID_NODE && dom.is_alive(p_box.node) ? style_result.get(dom, p_box.node) : nullptr;
}

// The box in view that stays put, as a node, and where its top is in the container's content. INVALID_NODE: nothing to hold on to.
NodeId HtmlView::_scroll_pick_anchor(BoxId p_box, float p_top, float p_height, float &r_y) const {
	const float origin = p_box == 0 ? 0.0f : layout_tree.boxes[p_box].scrollport_rect().position.y;
	const float bottom_edge = p_top + p_height;
	BoxId holder = p_box;
	BoxId best = INVALID_BOX; // the deepest box with a node that has been in view on the way down
	for (int depth = 0; depth < MAX_DESCENT; depth++) {
		const Box &h = layout_tree.boxes[holder];
		BoxId chosen = INVALID_BOX;
		bool fully = false;
		for (BoxId c = h.first_child; c != INVALID_BOX; c = layout_tree.boxes[c].next_sibling) {
			const Box &cb = layout_tree.boxes[c];
			if (!cb.anonymous && cb.node == INVALID_NODE) {
				continue;
			}
			if (cb.anonymous ? false : !anchor_ok(cb, _scroll_box_style(cb))) {
				continue;
			}
			if (cb.type == BOX_TEXT || cb.type == BOX_INLINE || cb.type == BOX_LINE_BREAK) {
				continue; // (text and inline boxes are in their line's block, which is the anchor)
			}
			const float top = cb.border_rect.position.y - origin;
			const float bottom = top + cb.border_rect.size.y;
			if (bottom <= p_top + KEEP_EPSILON) {
				continue; // above what is in view
			}
			if (top >= bottom_edge) {
				break; // below it, and so is what follows in the flow
			}
			chosen = c;
			fully = top >= p_top - KEEP_EPSILON && bottom <= bottom_edge + KEEP_EPSILON;
			break;
		}
		if (chosen == INVALID_BOX) {
			break;
		}
		const Box &cb = layout_tree.boxes[chosen];
		if (!cb.anonymous) {
			best = chosen;
		}
		const ComputedStyle *style = _scroll_box_style(cb);
		const bool holds = cb.first_child != INVALID_BOX && !cb.has_inline_children && !cb.contents_skipped && !(style && (style->is_scroll_container() || style->has_transform_family()));
		if ((fully && !cb.anonymous) || !holds) {
			break;
		}
		holder = chosen;
	}
	if (best == INVALID_BOX) {
		return INVALID_NODE;
	}
	r_y = layout_tree.boxes[best].border_rect.position.y - origin;
	return layout_tree.boxes[best].node;
}

// Notes the box the container keeps still, ahead of a layout (p_pos: its scroll offset now).
void HtmlView::_scroll_keep_arm_one(BoxId p_box, NodeId p_key, const Vector2 &p_pos) {
	const Box &b = layout_tree.boxes[p_box];
	const Rect2 port = p_box == 0 ? Rect2(Vector2(), get_size()) : b.scrollport_rect();
	if (p_pos.y <= START_EPSILON || port.size.y <= 0.0f) {
		scroll_anchors.erase(p_key);
		return;
	}
	const float origin = p_box == 0 ? 0.0f : port.position.y;
	ScrollAnchor &a = scroll_anchors[p_key];
	a.armed = false;
	if (a.node != INVALID_NODE && dom.is_alive(a.node, a.generation)) {
		NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(a.node);
		if (it && it->value < layout_tree.boxes.size()) {
			const Box &ab = layout_tree.boxes[it->value];
			const float top = ab.border_rect.position.y - origin;
			// Still in view: it is the one that stays. (Chrome keeps its anchor until it leaves the view too.)
			if (anchor_ok(ab, _scroll_box_style(ab)) && top + ab.border_rect.size.y > p_pos.y + KEEP_EPSILON && top < p_pos.y + port.size.y) {
				a.y = top;
				a.armed = true;
				return;
			}
		}
	}
	float y = 0.0f;
	const NodeId node = _scroll_pick_anchor(p_box, p_pos.y, port.size.y, y);
	if (node == INVALID_NODE) {
		scroll_anchors.erase(p_key);
		return;
	}
	a.node = node;
	a.generation = dom.get(node).generation;
	a.y = y;
	a.armed = true;
}

// Before a layout: every scrolled container that is anchored notes what it keeps still.
void HtmlView::_scroll_keep_arm() {
	if (layout_tree.boxes.is_empty()) {
		return;
	}
	// Nothing is scrolled away from its start and no anchor is kept: there is nothing to hold still, and nothing to forget (task 998).
	if (document_scroll.y <= START_EPSILON && scroll_positions.is_empty() && scroll_anchors.is_empty()) {
		return;
	}
	HtmlUI::FixedWork::scroll_keep_arms++;
	const ComputedStyle *viewport_st = style_result.viewport_style(dom);
	if (!viewport_st || viewport_st->scroll_anchor().overflow_anchor == 0) {
		_scroll_keep_arm_one(0, dom.get_document(), document_scroll);
	} else {
		scroll_anchors.erase(dom.get_document());
	}
	for (const BoxId i : layout_tree.scroll_containers) {
		if (i >= layout_tree.boxes.size()) {
			continue;
		}
		const Box &b = layout_tree.boxes[i];
		if (b.node == INVALID_NODE) {
			continue;
		}
		const ComputedStyle *style = _scroll_box_style(b);
		if (!style || !style->is_scroll_container() || style->scroll_anchor().overflow_anchor != 0) {
			continue;
		}
		if (rare.is_made() && rare->virtual_lists.has(b.node)) {
			continue; // a bind:virtual list keeps its own offset exact: its spacers and recycled rows are not content that moved
		}
		HashMap<NodeId, Vector2>::Iterator it = scroll_positions.find(b.node);
		if (!it) {
			continue; // never scrolled: at its start
		}
		if (rare.is_made() && style->scroll_anchor().scroll_follow != 0) {
			HashMap<NodeId, ScrollFollowState>::Iterator fs = rare->scroll_follow.find(b.node);
			if (fs && fs->value.pinned) {
				continue; // it follows its end: that is where it stays
			}
		}
		_scroll_keep_arm_one(i, b.node, it->value);
	}
}

// After a layout: the offset the container's scroll position should have (r_pos is the one it has). True when that is another.
bool HtmlView::_scroll_keep(BoxId p_box, NodeId p_key, bool p_follow, bool p_anchor, Vector2 &r_pos) {
	bool moved = false;
	bool pinned = false;
	if (p_follow) {
		ScrollFollowState &fs = rare.make().scroll_follow[p_key];
		const float max_y = _max_scroll(p_box).y;
		if (!fs.seen) {
			fs.seen = true;
			fs.pinned = true;
		} else if (Math::abs(r_pos.y - fs.last_set) > KEEP_EPSILON) {
			fs.pinned = r_pos.y >= fs.last_max - 1.0f; // somebody scrolled it: pinned again only if that was to the end
		}
		pinned = fs.pinned;
		if (pinned && Math::abs(r_pos.y - max_y) > KEEP_EPSILON) {
			r_pos.y = max_y;
			moved = true;
		}
		fs.last_set = MIN(r_pos.y, max_y);
		fs.last_max = max_y;
	}
	if (!pinned && p_anchor) {
		HashMap<NodeId, ScrollAnchor>::Iterator it = scroll_anchors.find(p_key);
		if (it && it->value.armed) {
			ScrollAnchor &a = it->value;
			a.armed = false;
			if (a.node != INVALID_NODE && dom.is_alive(a.node, a.generation)) {
				NodeBoxMap::ConstIterator box = layout_tree.node_to_box.find(a.node);
				if (box && box->value < layout_tree.boxes.size()) {
					const float origin = p_box == 0 ? 0.0f : layout_tree.boxes[p_box].scrollport_rect().position.y;
					const float top = layout_tree.boxes[box->value].border_rect.position.y - origin;
					const float delta = top - a.y;
					if (Math::abs(delta) > KEEP_EPSILON) {
						r_pos.y += delta;
						moved = true;
					}
					a.y = top;
				}
			}
		}
	}
	return moved;
}

void HtmlView::_fire_layout_scrolls() {
	if (scroll_moved_by_layout.is_empty()) {
		return;
	}
	LocalVector<ScrollMoved> moved;
	for (const ScrollMoved &m : scroll_moved_by_layout) {
		moved.push_back(m);
	}
	scroll_moved_by_layout.clear();
	for (const ScrollMoved &m : moved) {
		if (_alive(m.node)) {
			_fire(SNAME("scroll"), m.node.id, m.document, false);
		}
	}
}
