/**************************************************************************/
/*  layout_tree.cpp                                                       */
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

#include "layout_tree.h"

#include "../dom/html_dom.h"
#include "../paint/clip_geometry.h"
#include "paragraph_cache.h"
#include "transform_context.h"

#include "core/variant/array.h"
#include "servers/text/text_server.h"

// LayoutTree: lifetime of the text server resources, hit testing and the parity harness dump.

namespace HtmlUI {

const char *incremental_bail_name(IncrementalBail p_reason) {
	switch (p_reason) {
		case INCREMENTAL_BAIL_NONE:
			return "none";
		case INCREMENTAL_BAIL_NOT_RETAINED:
			return "not_retained";
		case INCREMENTAL_BAIL_VIEWPORT_FLOWS:
			return "viewport_flows";
		case INCREMENTAL_BAIL_DEAD_BOXES:
			return "dead_boxes";
		case INCREMENTAL_BAIL_COUNTERS:
			return "counters";
		case INCREMENTAL_BAIL_TOP_LAYER:
			return "top_layer";
		case INCREMENTAL_BAIL_SPLIT_GROUPS:
			return "split_groups";
		case INCREMENTAL_BAIL_COLLAPSED_TABLES:
			return "collapsed_tables";
		case INCREMENTAL_BAIL_NO_OWNER:
			return "no_owner";
		case INCREMENTAL_BAIL_PLACED_APART_UNCONFINED:
			return "placed_apart_unconfined";
		case INCREMENTAL_BAIL_TOP_LAYER_IN_REGION:
			return "top_layer_in_region";
		case INCREMENTAL_BAIL_ANCHORED_IN_REGION:
			return "anchored_in_region";
		case INCREMENTAL_BAIL_ANCHOR_IN_REGION:
			return "anchor_in_region";
		case INCREMENTAL_BAIL_ANCHOR_INDEX_IN_REGION:
			return "anchor_index_in_region";
		case INCREMENTAL_BAIL_COUNTERS_REBUILD:
			return "counters_rebuild";
		case INCREMENTAL_BAIL_NEW_ANCHOR_POSITIONING:
			return "new_anchor_positioning";
		case INCREMENTAL_BAIL_NEW_COLLAPSED_TABLE:
			return "new_collapsed_table";
		case INCREMENTAL_BAIL_SPLIT_GROUPS_REBUILD:
			return "split_groups_rebuild";
		case INCREMENTAL_BAIL_NEW_ANCHOR_OUTSIDE:
			return "new_anchor_outside";
		case INCREMENTAL_BAIL_FRAME_CHANGED:
			return "frame_changed";
		case INCREMENTAL_BAIL_POSITIONED_IN_FRAME:
			return "positioned_in_frame";
		case INCREMENTAL_BAIL_RELATIVE_IN_FRAME:
			return "relative_in_frame";
		case INCREMENTAL_BAIL_FLOW_TURNED:
			return "flow_turned";
		case INCREMENTAL_BAIL_SOFT_ABORT:
			return "soft_abort";
		case INCREMENTAL_BAIL_PLACED_APART_NOT_DONE:
			return "placed_apart_not_done";
		case INCREMENTAL_BAIL_SUMMARY_GUARD:
			return "summary_guard";
		case INCREMENTAL_BAIL_COUNT:
			break;
	}
	return "";
}

void LayoutTree::sync_styles(const Dom &p_dom, const StyleResult &p_styles) {
	const uint64_t end = p_styles.move_end();
	if (style_sync_epoch != p_styles.styles.epoch()) {
		// Another pool (a full restyle): nothing of the old pointers is good, and the layout that follows is in full (retained_epoch).
		style_sync_epoch = p_styles.styles.epoch();
		style_move_cursor = end;
		return;
	}
	if (style_move_cursor == end) {
		return;
	}
	if (style_move_cursor < p_styles.moves_base) {
		style_move_cursor = end;
		if (boxes.size() > 1) {
			retained = false;
			retained_epoch = 0; // lay out in full
		}
		return;
	}
	LocalVector<BoxId> stack;
	for (uint64_t i = style_move_cursor; i < end; i++) {
		const StyleMove &m = p_styles.moves[(uint32_t)(i - p_styles.moves_base)];
		const NodeId node = m.node;
		if (!p_dom.is_alive(node)) {
			continue;
		}
		const ComputedStyle *current = p_styles.get(p_dom, node);
		if (!current) {
			continue; // no style: its boxes are made again
		}
		// A box reads the style of its element, and a text box that of its parent element.
		auto repoint = [&](Box &b) {
			if (b.style == m.from) {
				b.style = current;
			}
			if (b.pstyle == m.from) {
				b.pstyle = current;
			}
			if (b.cache_cur.key.style == m.from) {
				b.cache_cur.key.style = current;
			}
			if (b.has_cache_prev() && b.cache_prev().key.style == m.from) {
				b.cache_prev_mut().key.style = current;
			}
		};
		auto is_own = [&](const Box &b) {
			if (b.node == node) {
				return true;
			}
			if (b.node != INVALID_NODE && p_dom.is_alive(b.node)) {
				const Node &bn = p_dom.get(b.node);
				return bn.type == NODE_TEXT && bn.parent == node;
			}
			return false;
		};
		const BoxId *principal = node_to_box.getptr(node);
		if (!split_groups.is_empty()) {
			// An inline split around a block is several boxes of the element, in its parent's place: look at them all.
			for (uint32_t k = 1; k < boxes.size(); k++) {
				if (is_own(boxes[k])) {
					repoint(boxes[k]);
				}
			}
		} else if (!principal || *principal >= boxes.size() || boxes[*principal].node != node) {
			// No box of its own (display: contents): its text children are what reads its style.
			for (NodeId c = p_dom.get(node).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
				if (p_dom.get(c).type != NODE_TEXT) {
					continue;
				}
				if (const BoxId *tb = node_to_box.getptr(c)) {
					if (*tb < boxes.size() && boxes[*tb].node == c) {
						repoint(boxes[*tb]);
					}
				}
			}
		} else {
			// Its box and what is inside it, without the boxes of other elements (which may be on the same slot).
			stack.clear();
			stack.push_back(*principal);
			while (!stack.is_empty()) {
				const BoxId id = stack[stack.size() - 1];
				stack.resize(stack.size() - 1);
				Box &b = boxes[id];
				if (is_own(b)) {
					repoint(b);
				}
				for (BoxId c = b.first_child; c != INVALID_BOX; c = boxes[c].next_sibling) {
					const Box &cb = boxes[c];
					if (cb.node != INVALID_NODE && cb.node != node && p_dom.is_alive(cb.node) && p_dom.get(cb.node).type == NODE_ELEMENT) {
						continue;
					}
					stack.push_back(c);
				}
			}
		}
	}
	style_move_cursor = end;
}

void LayoutTree::clear() {
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	if (ts) {
		for (uint32_t i = 0; i < boxes.size(); i++) {
			Box &bx = boxes[i];
			for (int f = 0; f < bx.text_fragments.size(); f++) {
				if (bx.text_fragments[f].shaped.is_valid()) {
					paragraph_cache_release(bx.text_fragments[f].shaped);
				}
			}
			paragraph_cache_release(bx.paragraph);
		}
	}
	boxes.clear();
	fonts_in_use.clear(); // after the shaped text is freed
	fonts_in_use_ids.clear();
	for (ComputedStyle *s : anonymous_styles) {
		memdelete(s);
	}
	anonymous_styles.clear();
	first_line_styles.clear();
	paragraph_keeps.clear();
	node_to_box.clear();
	dropped_children.clear();
	layout_stamp++;
	hit_special.clear();
	positioned_children.clear();
	top_layer.clear();
	top_layer_nodes.clear();
	anchored.clear();
	anchored_next = 0;
	anchored_state.clear();
	anchored_static.clear();
	anchored_base.clear();
	anchor_placement.clear();
	anchor_trial = false;
	anchor_trial_deferred.clear();
	anchor_index.clear();
	if (anchor_reuse_state) {
		anchor_reuse_state->memo.clear();
		anchor_reuse_state->options.clear();
		anchor_reuse_state->lookups.clear();
		anchor_reuse_state->index_epoch = 0;
	}
	anchor_epoch++;
	has_anchored = false;
	has_flows = false;
	has_columns = false;
	sticky_boxes.clear();
	has_collapsed_tables = false;
	frame_views.clear();
	split_groups.clear();
	mc_undo.clear();
	mc_plan.clear();
	mc_planned.clear();
	mc_nested.clear();
	viewport_width = 0.0f;
	viewport_height = 0.0f;
	document_scroll_size = Vector2();
	retained = false;
	retained_epoch = 0;
	style_move_cursor = 0;
	style_sync_epoch = 0;
	retained_viewport = Vector2();
	dead_boxes = 0;
	counters_author = false;
	counters_exotic = false;
	if (counter_states) {
		memdelete(counter_states);
		counter_states = nullptr;
	}
	damage.mark_full();
}

// ---------------------------------------------------------------------------------------------------------------------
// Hit testing

namespace {

struct HitCtx {
	const LayoutTree &tree;
	Vector2 point; // In view space; a box's frame is this plus the scroll of the boxes around it (see hit_box()).
};

// Paint order classes (CSS 2 Appendix E, simplified to one level of stacking per parent): negative z-index, in flow,
// positioned with z-index auto/0, positive z-index.
int paint_class(const Box &p_box) {
	const ComputedStyle *s = p_box.style;
	if (!s || p_box.type == BOX_TEXT) {
		return 1;
	}
	bool positioned = s->position != POSITION_STATIC;
	// A transform, a filter, a backdrop-filter, a blend mode or isolation make a stacking context painted like a positioned z-index: 0 one.
	if (!positioned && !s->has_transform_family() && s->effects().filter.is_empty() && s->effects().backdrop_filter.is_empty() && s->mix_blend_mode == BLEND_NORMAL && !s->isolation_isolate && s->clip().clip_path.kind == ClipPath::NONE && !s->has_mask() && s->mask().box_reflect.none && !s->will_change_stacking()) {
		return 1;
	}
	if (s->z_index_auto || s->z_index == 0) {
		return 2;
	}
	return s->z_index < 0 ? 0 : 3;
}

bool targetable(const Box &p_box) {
	return p_box.style && p_box.style->pointer_events && p_box.style->visibility == VISIBILITY_VISIBLE;
}

bool hits_self(const Box &p_box, const Vector2 &p_point) {
	if (p_box.type == BOX_INLINE) {
		for (int i = 0; i < p_box.inline_fragments.size(); i++) {
			if (p_box.inline_fragments[i].border_rect.has_point(p_point)) {
				return true;
			}
		}
		return false;
	}
	if (p_box.type == BOX_TEXT) {
		return false;
	}
	if (p_box.block_fragments.size() >= 2) {
		// A block cut over columns is only where its pieces are, not in the gaps between them.
		for (int i = 0; i < p_box.block_fragments.size(); i++) {
			if (p_box.block_fragments[i].border_rect.has_point(p_point)) {
				return true;
			}
		}
		return false;
	}
	return p_box.border_rect.has_point(p_point);
}

BoxId hit_box(const HitCtx &p_ctx_in, BoxId p_id, bool p_has_clip, const Rect2 &p_clip_in, Vector2 p_shift = Vector2(), const Matrix4 *p_plane = nullptr);

// The planes of a 3D rendering context, nearest first: the first that is hit takes the pointer.
BoxId hit_context(const HitCtx &p_ctx_in, BoxId p_root, bool p_has_clip, const Rect2 &p_clip, const Vector2 &p_shift) {
	LocalVector<TransformPlane> planes;
	transform_collect_planes(p_ctx_in.tree, p_root, planes);
	for (int i = (int)planes.size() - 1; i >= 0; i--) {
		if (!planes[i].in_front) {
			continue;
		}
		if (planes[i].is_piece()) {
			// A plane another one crosses was cut along the line: only its piece answers where the pointer is on it.
			Vector2 local;
			if (!planes[i].matrix.unproject_to_plane(p_ctx_in.point + p_shift, local) || !planes[i].contains(local)) {
				continue;
			}
		}
		const BoxId h = hit_box(p_ctx_in, planes[i].box, p_has_clip, p_clip, p_shift, &planes[i].matrix);
		if (h != INVALID_BOX) {
			return h;
		}
	}
	return INVALID_BOX;
}

// p_shift: what the scroll of the boxes this one is inside adds to the pointer to put it in this box's own coordinates (the
// boxes sit where layout put them; scrolling moves what is painted and what can be hit, not the boxes). A fixed box is not
// scrolled by its ancestors. p_plane: the box is a plane of a 3D rendering context, and this is all of its matrix.
BoxId hit_box(const HitCtx &p_ctx_in, BoxId p_id, bool p_has_clip, const Rect2 &p_clip_in, Vector2 p_shift, const Matrix4 *p_plane) {
	const Box &bx = p_ctx_in.tree.boxes[p_id];
	if (bx.type == BOX_TEXT || bx.position_hidden) {
		return INVALID_BOX;
	}
	bool p_has_clip_local = p_has_clip;
	Rect2 p_clip = p_clip_in;
	if (bx.style && bx.style->position == POSITION_FIXED && p_shift != Vector2()) {
		p_shift = Vector2();
		p_has_clip_local = false;
	}
	p_has_clip = p_has_clip_local;
	HitCtx p_ctx{ p_ctx_in.tree, p_ctx_in.point + p_shift };
	if (p_has_clip && !p_clip.has_point(p_ctx.point)) {
		return INVALID_BOX;
	}
	HitCtx base{ p_ctx_in.tree, p_ctx_in.point }; // what the children's points are measured from
	if (bx.style && !bx.anonymous) {
		if (!p_plane) {
			if (transform_is_participant(p_ctx_in.tree, p_id)) {
				return INVALID_BOX; // its context hits it
			}
			if (transform_is_context_root(p_ctx_in.tree, p_id)) {
				return hit_context(p_ctx_in, p_id, p_has_clip, p_clip, p_shift);
			}
		}
		// The box's matrix (a transform of its own, and the perspective its parent gives it): the pointer is looked for where the plane
		// of the box is under it, in the box's own coordinates, which is also where what is inside it is.
		Matrix4 own;
		bool has_matrix = false;
		if (p_plane) {
			own = *p_plane;
			has_matrix = true;
		} else {
			own = transform_box_matrix(p_ctx_in.tree, p_id, &has_matrix);
		}
		if (has_matrix) {
			if (bx.style->transform3d().backface_hidden && transform_plane_is_backface(own)) {
				return INVALID_BOX;
			}
			Vector2 local;
			if (!own.unproject_to_plane(p_ctx.point, local)) {
				return INVALID_BOX;
			}
			p_ctx.point = local;
			base.point = local;
			p_shift = Vector2();
			// What clipped this box clipped its picture: the pointer was tested against it above, where the picture is.
			p_has_clip = false;
		}
	}
	if (bx.style && bx.style->clip().clip_path.kind != ClipPath::NONE) {
		// clip-path: what is outside the shape cannot be hit, nor can anything inside the box that is. The shape is in the box's own
		// coordinates, which is where the pointer is now (after its transform).
		ResolvedClip shape;
		if (html_ui_resolve_clip_path(bx, *bx.style, shape) && !shape.contains(p_ctx.point)) {
			return INVALID_BOX;
		}
	}
	bool clips = p_id != 1 && bx.style && bx.type != BOX_INLINE && bx.style->clips_contents();
	bool child_has_clip = p_has_clip;
	Rect2 child_clip = p_clip;
	Vector2 child_shift = p_shift;
	if (clips) {
		Rect2 pr = bx.scrollport_rect();
		child_clip = p_has_clip ? p_clip.intersection(pr) : pr;
		child_has_clip = true;
	}
	if (bx.scroll_position() != Vector2() && bx.style && bx.style->is_scroll_container()) {
		// What is inside is where it is plus the scroll: the pointer and the clip move with it.
		child_shift += bx.scroll_position();
		child_clip.position += bx.scroll_position();
	}
	// Children in reverse paint order. A child whose ink (where it and what is inside it can be hit) leaves the pointer out cannot answer,
	// so it is not even sorted: on a list of thousands of rows that is the whole cost. Not where a child can be somewhere else than its
	// ink says: a box with a transform, fixed or sticky below it, anchor positioning, a perspective or a 3D context about it.
	const LayoutTree &tree = p_ctx.tree;
	const bool prune = tree.hit_pruning && !tree.has_anchored && bx.style && bx.style->transform3d().perspective <= 0.0f && !bx.style->transform3d().transform_style_preserve_3d;
	const Vector2 kid_point = base.point + child_shift;
	// The children go into the tree's scratch, one level above the levels of the boxes this call is inside (a guard cuts it back to what it
	// was on every way out): a descent allocates nothing once the scratch has grown to the depth it needs. An entry is the paint class
	// in the high word and the box in the low one.
	LocalVector<uint64_t> &scratch = tree.hit_scratch;
	struct ScratchGuard {
		LocalVector<uint64_t> &v;
		uint32_t size;
		~ScratchGuard() { v.resize(size); }
	};
	const uint32_t scratch_base = scratch.size();
	ScratchGuard scratch_guard{ scratch, scratch_base };
	// content-visibility: hidden skips what is inside: nothing in it can be hit (the box itself still can).
	const bool contents_skipped = bx.contents_skipped || (bx.style && bx.style->used_content_visibility() == CONTENT_VISIBILITY_HIDDEN);
	for (BoxId c = contents_skipped ? INVALID_BOX : bx.first_child; c != INVALID_BOX; c = tree.boxes[c].next_sibling) {
		const Box &kb = tree.boxes[c];
		if (kb.top_layer) { // the top layer is tested first, on its own (LayoutTree::hit_test())
			continue;
		}
		if (prune && kb.hit_ink_valid && c < tree.hit_special.size() && !tree.hit_special[c] && !kb.hit_rect().has_point(kid_point)) {
			continue;
		}
		scratch.push_back(((uint64_t)paint_class(kb) << 32) | c);
	}
	const uint32_t scratch_end = scratch.size();
	for (int cls = 3; cls >= 0; cls--) {
		const uint32_t group_start = scratch.size();
		for (uint32_t i = scratch_base; i < scratch_end; i++) {
			if ((int)(scratch[i] >> 32) == cls) {
				scratch.push_back(scratch[i]);
			}
		}
		if (scratch.size() == group_start) {
			continue;
		}
		if (cls == 0 || cls == 3) {
			// Order by z-index (descending), tree order breaking ties (later wins). Insertion sort by z (stable): ascending paint order,
			// then walked from the top.
			for (uint32_t i = group_start + 1; i < scratch.size(); i++) {
				const uint64_t key = scratch[i];
				const int kz = tree.boxes[(BoxId)(key & 0xFFFFFFFFu)].style->z_index;
				int j = (int)i - 1;
				while (j >= (int)group_start && tree.boxes[(BoxId)(scratch[j] & 0xFFFFFFFFu)].style->z_index > kz) {
					scratch[j + 1] = scratch[j];
					j--;
				}
				scratch[j + 1] = key;
			}
		}
		for (int i = (int)scratch.size() - 1; i >= (int)group_start; i--) {
			// (what the descent below adds sits above this level and is cut back when it returns)
			BoxId h = hit_box(base, (BoxId)(scratch[i] & 0xFFFFFFFFu), child_has_clip, child_clip, child_shift);
			if (h != INVALID_BOX) {
				return h;
			}
		}
		scratch.resize(group_start);
	}
	if (targetable(bx) && hits_self(bx, p_ctx.point)) {
		// Anonymous boxes are not event targets: report the box that generated them.
		BoxId id = p_id;
		while (id != INVALID_BOX && p_ctx.tree.boxes[id].node == INVALID_NODE) {
			id = p_ctx.tree.boxes[id].parent;
		}
		return id;
	}
	return INVALID_BOX;
}

} // namespace

namespace {

// Whether where a box can be hit differs from its ink: it has a transform, is fixed or sticky, or something under it is.
bool hit_special_self(const Box &p_box) {
	const ComputedStyle *s = p_box.style;
	return s && s->hit_special();
}

} // namespace

void LayoutTree::refresh_hit_special(uint32_t p_style_stamp) const {
	if (hit_key_layout == layout_stamp && hit_key_style == p_style_stamp && hit_key_boxes == boxes.size() && hit_special.size() == boxes.size()) {
		return;
	}
	hit_key_layout = layout_stamp;
	hit_key_style = p_style_stamp;
	hit_key_boxes = boxes.size();
	hit_special_rebuilds++;
	hit_special.resize(boxes.size());
	for (uint32_t i = 0; i < hit_special.size(); i++) {
		hit_special[i] = 0;
	}
	// Parents before children (breadth first), then the flags run up in the reverse order.
	LocalVector<BoxId> &order = hit_order;
	order.clear();
	order.push_back(0);
	for (uint32_t i = 0; i < order.size(); i++) {
		for (BoxId c = boxes[order[i]].first_child; c != INVALID_BOX; c = boxes[c].next_sibling) {
			order.push_back(c);
		}
	}
	for (int i = (int)order.size() - 1; i >= 0; i--) {
		const BoxId b = order[i];
		if (hit_special_self(boxes[b])) {
			hit_special[b] = 1;
		}
		const BoxId parent = boxes[b].parent;
		if (hit_special[b] && parent != INVALID_BOX && parent < hit_special.size()) {
			hit_special[parent] = 1;
		}
	}
}

bool LayoutTree::in_viewport_layer(const Dom &p_dom, BoxId p_box) const {
	if (!layer_available || p_box >= boxes.size()) {
		return false;
	}
	const Box *bx = &boxes[p_box];
	if (!bx->top_layer || bx->node == INVALID_NODE) {
		return false;
	}
	if (bx->pseudo == PSEUDO_ELEMENT_BACKDROP) {
		const NodeBoxMap::ConstIterator it = node_to_box.find(bx->node); // the element's own box: its style decides
		if (!it || it->value >= boxes.size()) {
			return false;
		}
		bx = &boxes[it->value];
	}
	const ComputedStyle *st = bx->style;
	if (!st || !p_dom.is_alive(bx->node)) {
		return false;
	}
	if (st->godot_layer != 0) {
		return st->godot_layer == 2;
	}
	// auto: what the engine makes itself (pickers, menus, bubbles, tooltips) and a popover placed against an anchor, which are popups;
	// a dialog is a page of its own and stays in the view.
	if (p_dom.get(bx->node).internal) {
		return true;
	}
	return p_dom.get(bx->node).tag != SNAME("dialog") && st->uses_anchor_positioning();
}

bool LayoutTree::scan_viewport_layer(const Dom &p_dom) const {
	if (!layer_available) {
		return false;
	}
	for (const TopLayerEntry &e : top_layer) {
		if ((e.box != INVALID_BOX && in_viewport_layer(p_dom, e.box)) || (e.backdrop != INVALID_BOX && in_viewport_layer(p_dom, e.backdrop))) {
			return true;
		}
	}
	return false;
}

BoxId LayoutTree::hit_test(const Vector2 &p_point, uint32_t p_style_stamp) const {
	hit_test_count++;
	if (boxes.size() < 2) {
		return INVALID_BOX;
	}
	if (hit_pruning) {
		refresh_hit_special(p_style_stamp);
	}
	HitCtx ctx{ *this, p_point };
	// The top layer, front to back: an element and what is inside it, then its backdrop, then the one below.
	// Outside the view only what the viewport layer holds can be hit: the page, and what is laid out in the view, ends at its edge.
	const bool outside = layer_active && dom && !Rect2(0, 0, viewport_width, viewport_height).has_point(p_point);
	for (int i = (int)top_layer.size() - 1; i >= 0; i--) {
		const TopLayerEntry &e = top_layer[i];
		BoxId h = INVALID_BOX;
		if (e.box != INVALID_BOX && (!outside || in_viewport_layer(*dom, e.box))) {
			const bool fixed = boxes[e.box].style && boxes[e.box].style->position == POSITION_FIXED;
			h = hit_box(ctx, e.box, false, Rect2(), fixed ? Vector2() : boxes[0].scroll_position());
		}
		if (h == INVALID_BOX && e.backdrop != INVALID_BOX && (!outside || in_viewport_layer(*dom, e.backdrop))) {
			h = hit_box(ctx, e.backdrop, false, Rect2(), Vector2());
		}
		if (h != INVALID_BOX) {
			return h;
		}
	}
	if (outside) {
		return INVALID_BOX;
	}
	BoxId h = hit_box(ctx, 1, false, Rect2(), boxes[0].scroll_position());
	if (h == INVALID_BOX && Rect2(0, 0, viewport_width, viewport_height).has_point(p_point)) {
		return 1; // The canvas belongs to the root element.
	}
	return h;
}

// ---------------------------------------------------------------------------------------------------------------------
// Dump

namespace {

// "html>body>div:nth-child(2)": tag names from html down, :nth-child(n) (1-based among element siblings) on everything but
// html and body.
String element_path(const Dom &p_dom, NodeId p_node) {
	Vector<String> parts;
	for (NodeId n = p_node; n != INVALID_NODE && p_dom.get(n).type == NODE_ELEMENT; n = p_dom.get(n).parent) {
		String tag = String(p_dom.get(n).tag);
		if (tag != "html" && tag != "body") {
			int index = 1;
			for (NodeId s = p_dom.get(n).prev_sibling; s != INVALID_NODE; s = p_dom.get(s).prev_sibling) {
				if (p_dom.get(s).type == NODE_ELEMENT) {
					index++;
				}
			}
			tag += ":nth-child(" + itos(index) + ")";
		}
		parts.push_back(tag);
	}
	String path;
	for (int i = parts.size() - 1; i >= 0; i--) {
		if (!path.is_empty()) {
			path += ">";
		}
		path += parts[i];
	}
	return path;
}

Array rect_array(const Rect2 &p_r) {
	Array a;
	a.push_back(p_r.position.x);
	a.push_back(p_r.position.y);
	a.push_back(p_r.size.x);
	a.push_back(p_r.size.y);
	return a;
}

} // namespace

Dictionary LayoutTree::dump(const Dom &p_dom) const {
	Dictionary out;
	Array vp;
	vp.push_back(viewport_width);
	vp.push_back(viewport_height);
	out["viewport"] = vp;
	Array list;

	// Text fragments per DOM element (Range.getClientRects of its direct text nodes).
	HashMap<NodeId, Array> text_rects;
	for (uint32_t i = 0; i < boxes.size(); i++) {
		const Box &bx = boxes[i];
		if (bx.type != BOX_TEXT || bx.node == INVALID_NODE || bx.pseudo != PSEUDO_ELEMENT_NONE || !p_dom.is_alive(bx.node)) {
			continue;
		}
		NodeId parent = p_dom.get(bx.node).parent;
		if (parent == INVALID_NODE || p_dom.get(parent).tag == SNAME("option")) {
			continue; // Blink reports no client rects for the text of an option.
		}
		Array &arr = text_rects[parent];
		int hidden_at = 0; // the next of bx.hidden_text to report: those cut away by an ellipsis come in line order with the rest
		for (int f = 0; f <= bx.text_fragments.size(); f++) {
			while (hidden_at < bx.hidden_text.size() && bx.hidden_text[hidden_at].after <= f) {
				arr.push_back(rect_array(bx.hidden_text[hidden_at++].rect));
			}
			if (f == bx.text_fragments.size()) {
				break;
			}
			const TextFragment &tf = bx.text_fragments[f];
			if (tf.ellipsis && tf.unclipped_width() > 0.0f) {
				const float x = tf.ellipsis_leading ? tf.rect.position.x + tf.rect.size.x - tf.unclipped_width() : tf.rect.position.x; // the cut text ends where the kept text does
				arr.push_back(rect_array(Rect2(Point2(x, tf.rect.position.y), Size2(tf.unclipped_width(), tf.rect.size.y))));
			}
			arr.push_back(rect_array(tf.rect));
		}
	}

	LocalVector<BoxId> stack;
	if (boxes.size() > 1) {
		stack.push_back(1);
	}
	while (!stack.is_empty()) {
		BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &bx = boxes[id];
		if (bx.split_primary == INVALID_BOX && bx.node != INVALID_NODE && bx.pseudo == PSEUDO_ELEMENT_NONE && bx.type != BOX_TEXT && bx.type != BOX_LINE_BREAK && p_dom.is_alive(bx.node) && p_dom.get(bx.node).type == NODE_ELEMENT && !p_dom.get(bx.node).internal) {
			Dictionary e;
			e["path"] = element_path(p_dom, bx.node);
			e["id"] = String(p_dom.get(bx.node).id);
			e["tag"] = String(p_dom.get(bx.node).tag);
			e["x"] = bx.border_rect.position.x;
			e["y"] = bx.border_rect.position.y;
			e["w"] = bx.border_rect.size.x;
			e["h"] = bx.border_rect.size.y;
			if (id != 1 && bx.style && bx.type != BOX_INLINE && bx.style->is_scroll_container() && bx.node != p_dom.get_document_element() && bx.node != p_dom.get_body()) {
				Array sc; // scrollWidth, scrollHeight (a scroll container that is not the document's)
				sc.push_back(bx.scroll_size.x);
				sc.push_back(bx.scroll_size.y);
				e["scroll"] = sc;
			}
			// content-visibility: hidden, or auto and away: the contents are skipped, so the dump (and the reference's) stops at the box
			// itself, with no text and no descendants.
			const bool skipped = bx.contents_skipped || (bx.style && bx.style->used_content_visibility() == CONTENT_VISIBILITY_HIDDEN);
			const Array *tr = skipped ? nullptr : text_rects.getptr(bx.node);
			e["text"] = tr ? *tr : Array();
			list.push_back(e);
			if (skipped) {
				continue;
			}
		}
		LocalVector<BoxId> kids;
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = boxes[c].next_sibling) {
			kids.push_back(c);
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
	}
	// The options of a select that is closed have no box here (they are in its picker, or in its list box); Blink gives them an
	// empty one, so a page's options are reported the same way.
	for (NodeId n = 1; n < p_dom.size(); n++) {
		if (!p_dom.is_alive(n) || p_dom.get(n).type != NODE_ELEMENT || p_dom.get(n).internal || node_to_box.has(n)) {
			continue;
		}
		const StringName &tag = p_dom.get(n).tag;
		if (tag != SNAME("option") && tag != SNAME("optgroup")) {
			continue;
		}
		Dictionary e;
		e["path"] = element_path(p_dom, n);
		e["id"] = String(p_dom.get(n).id);
		e["tag"] = String(tag);
		e["x"] = 0.0f;
		e["y"] = 0.0f;
		e["w"] = 0.0f;
		e["h"] = 0.0f;
		e["text"] = Array();
		list.push_back(e);
	}
	out["boxes"] = list;
	return out;
}

} // namespace HtmlUI
