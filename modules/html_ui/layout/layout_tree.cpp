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
#include "paragraph_cache.h"

#include "core/variant/array.h"
#include "servers/text/text_server.h"

// LayoutTree: lifetime of the text server resources, hit testing and the parity harness dump.

namespace HtmlUI {

void LayoutTree::clear() {
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	if (ts) {
		for (uint32_t i = 0; i < boxes.size(); i++) {
			Box &bx = boxes[i];
			for (int f = 0; f < bx.text_fragments.size(); f++) {
				if (bx.text_fragments[f].shaped.is_valid()) {
					ts->free_rid(bx.text_fragments[f].shaped);
				}
			}
			paragraph_cache_release(bx.paragraph);
		}
	}
	boxes.clear();
	fonts_in_use.clear(); // after the shaped text is freed
	for (ComputedStyle *s : anonymous_styles) {
		memdelete(s);
	}
	anonymous_styles.clear();
	node_to_box.clear();
	positioned_children.clear();
	split_groups.clear();
	viewport_width = 0.0f;
	viewport_height = 0.0f;
	document_scroll_size = Vector2();
	retained = false;
	retained_styles = nullptr;
	retained_viewport = Vector2();
	dead_boxes = 0;
	counters_author = false;
	counters_exotic = false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Hit testing

namespace {

struct HitCtx {
	const LayoutTree &tree;
	Vector2 point; // in the view, as the pointer gives it
	// The scroll containers between the root and the box being tested, with the content offset that starts at each (the sum of
	// the scroll offsets down to and including it).
	mutable LocalVector<Pair<BoxId, Vector2>> chain;
};

// Paint order classes (CSS 2 Appendix E, simplified to one level of stacking per parent): negative z-index, in flow,
// positioned with z-index auto/0, positive z-index.
int paint_class(const Box &p_box) {
	const ComputedStyle *s = p_box.style;
	if (!s || p_box.type == BOX_TEXT) {
		return 1;
	}
	bool positioned = s->position != POSITION_STATIC;
	if (!positioned && s->transform.is_empty()) {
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
	return p_box.border_rect.has_point(p_point);
}

// p_point is where the pointer is in the frame of p_id's parent's content: the view's, moved by every scroll above. Positioned
// boxes whose containing block is further up are not moved by the scrolling below it, and fixed boxes by none.
BoxId hit_box(const HitCtx &p_ctx, BoxId p_id, const Vector2 &p_point) {
	const Box &bx = p_ctx.tree.boxes[p_id];
	if (bx.type == BOX_TEXT) {
		return INVALID_BOX;
	}
	Vector2 point = p_point;
	if (bx.style && bx.type != BOX_TEXT) {
		if (bx.style->position == POSITION_FIXED) {
			point = p_ctx.point;
		} else if (bx.style->position == POSITION_ABSOLUTE && bx.containing_block != INVALID_BOX) {
			// The scrolling that moves it is that of its containing block and everything above: not of a scroll container
			// between the two, which it is not inside.
			Vector2 moved;
			for (BoxId cb = bx.containing_block; cb != INVALID_BOX && moved == Vector2(); cb = p_ctx.tree.boxes[cb].parent) {
				for (uint32_t i = 0; i < p_ctx.chain.size(); i++) {
					if (p_ctx.chain[i].first == cb) {
						moved = p_ctx.chain[i].second;
						break;
					}
				}
			}
			point = p_ctx.point + moved;
		}
	}
	const bool clips = bx.style && bx.type != BOX_INLINE && (bx.style->overflow_x != OVERFLOW_VISIBLE || bx.style->overflow_y != OVERFLOW_VISIBLE);
	bool descend = true;
	Vector2 child_point = point;
	bool pushed = false;
	if (clips) {
		descend = bx.scrollport_rect().has_point(point);
		if (bx.style->is_scroll_container() && (bx.scroll_offset.x != 0.0f || bx.scroll_offset.y != 0.0f)) {
			child_point = point + bx.scroll_offset;
			const Vector2 base = p_ctx.chain.is_empty() ? Vector2() : p_ctx.chain[p_ctx.chain.size() - 1].second;
			p_ctx.chain.push_back(Pair<BoxId, Vector2>(p_id, base + bx.scroll_offset));
			pushed = true;
		}
	}
	BoxId result = INVALID_BOX;
	if (descend) {
		// Children in reverse paint order.
		LocalVector<BoxId> kids;
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = p_ctx.tree.boxes[c].next_sibling) {
			kids.push_back(c);
		}
		for (int cls = 3; cls >= 0 && result == INVALID_BOX; cls--) {
			if (cls == 0 || cls == 3) {
				// Order by z-index (descending), tree order breaking ties (later wins).
				LocalVector<BoxId> group;
				for (BoxId k : kids) {
					if (paint_class(p_ctx.tree.boxes[k]) == cls) {
						group.push_back(k);
					}
				}
				// Insertion sort by z (stable): ascending paint order, then walked from the top.
				for (uint32_t i = 1; i < group.size(); i++) {
					BoxId key = group[i];
					int kz = p_ctx.tree.boxes[key].style->z_index;
					int j = (int)i - 1;
					while (j >= 0 && p_ctx.tree.boxes[group[j]].style->z_index > kz) {
						group[j + 1] = group[j];
						j--;
					}
					group[j + 1] = key;
				}
				for (int i = (int)group.size() - 1; i >= 0 && result == INVALID_BOX; i--) {
					result = hit_box(p_ctx, group[i], child_point);
				}
			} else {
				for (int i = (int)kids.size() - 1; i >= 0 && result == INVALID_BOX; i--) {
					if (paint_class(p_ctx.tree.boxes[kids[i]]) != cls) {
						continue;
					}
					result = hit_box(p_ctx, kids[i], child_point);
				}
			}
		}
	}
	if (pushed) {
		p_ctx.chain.resize(p_ctx.chain.size() - 1);
	}
	if (result != INVALID_BOX) {
		return result;
	}
	if (targetable(bx) && hits_self(bx, point)) {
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

BoxId LayoutTree::hit_test(const Vector2 &p_point) const {
	if (boxes.size() < 2) {
		return INVALID_BOX;
	}
	HitCtx ctx{ *this, p_point, {} };
	const Vector2 doc_scroll = boxes[0].scroll_offset;
	if (doc_scroll != Vector2()) {
		ctx.chain.push_back(Pair<BoxId, Vector2>(0, doc_scroll));
	}
	BoxId h = hit_box(ctx, 1, p_point + doc_scroll);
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
		if (parent == INVALID_NODE) {
			continue;
		}
		Array &arr = text_rects[parent];
		for (int f = 0; f < bx.text_fragments.size(); f++) {
			const TextFragment &tf = bx.text_fragments[f];
			if (tf.ellipsis && tf.unclipped_width > 0.0f) {
				arr.push_back(rect_array(Rect2(tf.rect.position, Size2(tf.unclipped_width, tf.rect.size.y))));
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
		if (bx.split_primary == INVALID_BOX && bx.node != INVALID_NODE && bx.pseudo == PSEUDO_ELEMENT_NONE && bx.type != BOX_TEXT && bx.type != BOX_LINE_BREAK && p_dom.is_alive(bx.node) && p_dom.get(bx.node).type == NODE_ELEMENT) {
			Dictionary e;
			e["path"] = element_path(p_dom, bx.node);
			e["id"] = String(p_dom.get(bx.node).id);
			e["tag"] = String(p_dom.get(bx.node).tag);
			e["x"] = bx.border_rect.position.x;
			e["y"] = bx.border_rect.position.y;
			e["w"] = bx.border_rect.size.x;
			e["h"] = bx.border_rect.size.y;
			const Array *tr = text_rects.getptr(bx.node);
			e["text"] = tr ? *tr : Array();
			list.push_back(e);
		}
		LocalVector<BoxId> kids;
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = boxes[c].next_sibling) {
			kids.push_back(c);
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
	}
	out["boxes"] = list;
	return out;
}

} // namespace HtmlUI
