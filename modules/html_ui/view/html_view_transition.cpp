/**************************************************************************/
/*  html_view_transition.cpp                             */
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

// HtmlView, part seven: view transitions (CSS View Transitions 1, driven by script: HtmlView.start_view_transition()).

#include "html_view_transition.h"

#include "../paint/display_list_builder.h"
#include "html_view.h"

#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"

using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// The script object

void HtmlViewTransition::_bind_methods() {
	ClassDB::bind_method(D_METHOD("skip_transition"), &HtmlViewTransition::skip_transition);
	ClassDB::bind_method(D_METHOD("is_finished"), &HtmlViewTransition::is_finished);
	ClassDB::bind_method(D_METHOD("is_skipped"), &HtmlViewTransition::is_skipped);
	ClassDB::bind_method(D_METHOD("get_names"), &HtmlViewTransition::get_names);
	ADD_SIGNAL(MethodInfo("ready"));
	ADD_SIGNAL(MethodInfo("update_callback_done"));
	ADD_SIGNAL(MethodInfo("finished"));
}

void HtmlViewTransition::skip_transition() {
	HtmlView *view = Object::cast_to<HtmlView>(ObjectDB::get_instance(view_id));
	if (view) {
		view->view_transitions.skip(*view, this);
	} else if (!finished) {
		finished = true;
		skipped = true;
		emit_signal(SNAME("finished"));
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Capturing

static bool is_transition_tag(const StringName &p_tag) {
	return p_tag == StringName("godot-view-transition") || p_tag == StringName("godot-vt-group") || p_tag == StringName("godot-vt-image-pair") || p_tag == StringName("godot-vt-old") || p_tag == StringName("godot-vt-new");
}

// The elements with a view-transition-name, in tree order. False when two share a name (or one is called root): the transition is skipped.
bool ViewTransitions::_collect_named(HtmlView &p_view, LocalVector<Named> &r_out) const {
	const LayoutTree &tree = p_view.layout_tree;
	const Dom &dom = p_view.dom;
	r_out.clear();
	if (tree.boxes.size() < 2) {
		return true;
	}
	LocalVector<BoxId> stack;
	stack.push_back(1);
	bool ok = true;
	while (!stack.is_empty()) {
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &bx = tree.boxes[id];
		if (bx.node != INVALID_NODE && bx.pseudo == PSEUDO_ELEMENT_NONE && bx.type != BOX_TEXT && bx.type != BOX_LINE_BREAK && bx.split_primary == INVALID_BOX && bx.style && bx.style->view_transition_name != StringName() && dom.is_alive(bx.node) && dom.get(bx.node).type == NODE_ELEMENT && !is_transition_tag(dom.get(bx.node).tag)) {
			Named n;
			n.name = String(bx.style->view_transition_name);
			n.box = id;
			n.node = bx.node;
			n.rect = bx.border_rect;
			if (n.name == "root") {
				ok = false;
			}
			for (const Named &o : r_out) {
				if (o.name == n.name) {
					ok = false;
				}
			}
			r_out.push_back(n);
		}
		LocalVector<BoxId> kids;
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = tree.boxes[c].next_sibling) {
			kids.push_back(c);
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
	}
	return ok;
}

// The part of the display list that belongs to one named element (p_only its index), or to the page without any named element (-1): the
// way the drag image is cut out, except that an element with a name of its own inside another is left out of the outer one's.
void ViewTransitions::_extract(HtmlView &p_view, const LocalVector<Named> &p_named, int p_only, DisplayList &r_out) const {
	const LayoutTree &tree = p_view.layout_tree;
	const DisplayList &list = p_view.display_list;
	HashMap<BoxId, int> by_box;
	for (uint32_t i = 0; i < p_named.size(); i++) {
		by_box[p_named[i].box] = i;
	}
	r_out.clear();
	LocalVector<bool> included;
	for (int i = 0; i < list.ops.size(); i++) {
		const PaintOp &op = list.ops[i];
		bool inc = false;
		if (op.type == PAINT_POP_CLIP || op.type == PAINT_POP_LAYER) {
			if (!included.is_empty()) {
				inc = included[included.size() - 1];
				included.resize(included.size() - 1);
			}
		} else {
			int owner = -1;
			for (BoxId b = op.box; b != INVALID_BOX && b < tree.boxes.size(); b = tree.boxes[b].parent) {
				const int *found = by_box.getptr(b);
				if (found) {
					owner = *found;
					break;
				}
			}
			if (op.box == INVALID_BOX && op.type != PAINT_PUSH_CLIP && op.type != PAINT_PUSH_LAYER && op.type != PAINT_FOCUS_RING) {
				// Backgrounds, borders, shadows and images are not tied to a box: they belong to the innermost named element they lie in.
				float best = INFINITY;
				for (uint32_t k = 0; k < p_named.size(); k++) {
					const Rect2 r = p_named[k].rect.grow(1.0f);
					if (r.encloses(op.shape.rect) && r.get_area() < best) {
						best = r.get_area();
						owner = k;
					}
				}
			}
			inc = p_only < 0 ? owner < 0 : owner == p_only;
			if (op.type == PAINT_SLOT) {
				inc = false;
			}
			if (op.type == PAINT_PUSH_CLIP || op.type == PAINT_PUSH_LAYER) {
				included.push_back(inc);
			}
		}
		if (inc) {
			r_out.ops.push_back(op);
		}
	}
	r_out.gradients = list.gradients;
	r_out.styleboxes = list.styleboxes;
	r_out.materials = list.materials;
}

void ViewTransitions::_free_snapshot(Snapshot &p_snapshot) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (p_snapshot.painter) {
		p_snapshot.painter->clear();
		memdelete(p_snapshot.painter);
		p_snapshot.painter = nullptr;
	}
	if (rs) {
		if (p_snapshot.holder.is_valid()) {
			rs->free_rid(p_snapshot.holder);
		}
		if (p_snapshot.item.is_valid()) {
			rs->free_rid(p_snapshot.item);
		}
	}
	p_snapshot.holder = RID();
	p_snapshot.item = RID();
	p_snapshot.list.clear();
	p_snapshot.fonts.clear();
}

// One snapshot: the ops of p_only recorded into canvas items of their own.
void ViewTransitions::_capture(HtmlView &p_view, const LocalVector<Named> &p_named, int p_only, const Rect2 &p_rect, Snapshot &r_snapshot) {
	r_snapshot.rect = p_rect;
	_extract(p_view, p_named, p_only, r_snapshot.list);
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || r_snapshot.list.ops.is_empty()) {
		return;
	}
	r_snapshot.painter = memnew(CanvasPainter);
	if (!r_snapshot.painter->is_available()) {
		memdelete(r_snapshot.painter);
		r_snapshot.painter = nullptr;
		return;
	}
	if (!overlay_item.is_valid()) {
		overlay_item = rs->canvas_item_create();
		rs->canvas_item_set_parent(overlay_item, p_view.get_canvas_item());
		rs->canvas_item_set_visible(overlay_item, false);
	}
	r_snapshot.item = rs->canvas_item_create();
	rs->canvas_item_set_parent(r_snapshot.item, overlay_item);
	r_snapshot.holder = rs->canvas_item_create();
	rs->canvas_item_set_parent(r_snapshot.holder, r_snapshot.item);
	rs->canvas_item_set_transform(r_snapshot.holder, Transform2D(0.0f, -p_rect.position));
	r_snapshot.painter->replay(p_view.layout_tree, r_snapshot.list, r_snapshot.holder, true);
	r_snapshot.fonts = p_view.layout_tree.fonts_in_use;
}

// ---------------------------------------------------------------------------------------------------------------------
// The pseudo-element tree and its style

static String px(float p_value) {
	return String::num(p_value, 3) + "px";
}

// The user agent rules of the pseudo-elements, and a keyframes rule per group that moves it from where the old element was to where
// the new one is (CSS View Transitions 1, section 5.2: the default animations).
String ViewTransitions::_make_sheet(HtmlView &p_view) const {
	String css;
	css += "godot-view-transition { display: block; position: fixed; left: 0; top: 0; width: 100%; height: 100%; pointer-events: none }\n";
	css += "godot-vt-group { display: block; position: absolute; animation-duration: 0.25s; animation-fill-mode: both; animation-timing-function: ease }\n";
	css += "godot-vt-image-pair { display: block; position: absolute; left: 0; top: 0; width: 100%; height: 100% }\n";
	css += "godot-vt-old, godot-vt-new { display: block; position: absolute; left: 0; top: 0; width: 100%; height: auto; animation-duration: 0.25s; animation-fill-mode: both; animation-timing-function: ease }\n";
	css += "@keyframes -godot-vt-fade-out { to { opacity: 0 } }\n";
	css += "@keyframes -godot-vt-fade-in { from { opacity: 0 } }\n";
	for (uint32_t i = 0; i < entries.size(); i++) {
		const Entry &e = entries[i];
		const Rect2 to = e.has_new ? e.new_viewport_rect : e.old_viewport_rect;
		const String selector = e.is_root ? String("godot-vt-group[data-vt-name=\"root\"]") : "godot-vt-group[data-vt-name=\"" + e.name + "\"]";
		css += selector + " { left: " + px(to.position.x) + "; top: " + px(to.position.y) + "; width: " + px(to.size.x) + "; height: " + px(to.size.y);
		if (e.has_old && e.has_new) {
			css += "; animation-name: -godot-vt-group-" + itos(i) + " }\n";
			css += "@keyframes -godot-vt-group-" + itos(i) + " { from { left: " + px(e.old_viewport_rect.position.x) + "; top: " + px(e.old_viewport_rect.position.y) + "; width: " + px(e.old_viewport_rect.size.x) + "; height: " + px(e.old_viewport_rect.size.y) + " } }\n";
		} else {
			css += " }\n";
		}
		const String pair_name = "[data-vt-name=\"" + e.name + "\"]";
		if (e.has_old && e.has_new) {
			css += "godot-vt-old" + pair_name + " { animation-name: -godot-vt-fade-out }\n";
			css += "godot-vt-new" + pair_name + " { animation-name: -godot-vt-fade-in }\n";
		} else if (e.has_old) {
			css += "godot-vt-old" + pair_name + " { animation-name: -godot-vt-fade-out }\n";
		} else {
			css += "godot-vt-new" + pair_name + " { animation-name: -godot-vt-fade-in }\n";
		}
	}
	(void)p_view;
	return css;
}

void ViewTransitions::_build_tree(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	const NodeId root = p_view._root_element();
	overlay_root = dom.create_element(StringName("godot-view-transition"));
	dom.append_child(root, overlay_root);
	for (Entry &e : entries) {
		e.group = dom.create_element(StringName("godot-vt-group"));
		dom.set_attribute(e.group, StringName("data-vt-name"), e.name);
		dom.append_child(overlay_root, e.group);
		e.pair = dom.create_element(StringName("godot-vt-image-pair"));
		dom.set_attribute(e.pair, StringName("data-vt-name"), e.name);
		dom.append_child(e.group, e.pair);
		if (e.has_old) {
			e.old_element = dom.create_element(StringName("godot-vt-old"));
			dom.set_attribute(e.old_element, StringName("data-vt-name"), e.name);
			dom.set_attribute(e.old_element, StringName("data-vt-w"), rtos(e.old_snapshot.rect.size.x));
			dom.set_attribute(e.old_element, StringName("data-vt-h"), rtos(e.old_snapshot.rect.size.y));
			dom.append_child(e.pair, e.old_element);
		}
		if (e.has_new) {
			e.new_element = dom.create_element(StringName("godot-vt-new"));
			dom.set_attribute(e.new_element, StringName("data-vt-name"), e.name);
			dom.set_attribute(e.new_element, StringName("data-vt-w"), rtos(e.new_snapshot.rect.size.x));
			dom.set_attribute(e.new_element, StringName("data-vt-h"), rtos(e.new_snapshot.rect.size.y));
			dom.append_child(e.pair, e.new_element);
		}
	}
}

// Puts each snapshot where its pseudo-element is, as big and as see-through as the pseudo-element's style says.
void ViewTransitions::_sync_visuals(HtmlView &p_view) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	const LayoutTree &tree = p_view.layout_tree;
	auto box_of = [&](NodeId p_node) -> const Box * {
		if (p_node == INVALID_NODE) {
			return nullptr;
		}
		HashMap<NodeId, BoxId>::ConstIterator it = tree.node_to_box.find(p_node);
		return it && it->value < tree.boxes.size() ? &tree.boxes[it->value] : nullptr;
	};
	for (Entry &e : entries) {
		const Box *group = box_of(e.group);
		const ComputedStyle *gs = group ? group->style : nullptr;
		if (e.group_item.is_valid()) {
			const bool shown = group && gs && gs->display != DISPLAY_NONE && gs->visibility == VISIBILITY_VISIBLE;
			rs->canvas_item_set_visible(e.group_item, shown);
			if (shown) {
				rs->canvas_item_set_transform(e.group_item, html_ui_build_transform(*gs, group->border_rect));
				rs->canvas_item_set_modulate(e.group_item, Color(1, 1, 1, gs->opacity));
			}
		}
		for (int which = 0; which < 2; which++) {
			Snapshot &snap = which == 0 ? e.old_snapshot : e.new_snapshot;
			const Box *el = box_of(which == 0 ? e.old_element : e.new_element);
			if (!snap.item.is_valid()) {
				continue;
			}
			const ComputedStyle *es = el ? el->style : nullptr;
			const bool shown = el && es && es->display != DISPLAY_NONE && es->visibility == VISIBILITY_VISIBLE && snap.rect.size.x > 0.0f && snap.rect.size.y > 0.0f;
			rs->canvas_item_set_visible(snap.item, shown);
			if (!shown) {
				continue;
			}
			const Rect2 r = el->border_rect;
			const Transform2D place(Vector2(r.size.x / snap.rect.size.x, 0.0f), Vector2(0.0f, r.size.y / snap.rect.size.y), r.position);
			rs->canvas_item_set_transform(snap.item, html_ui_build_transform(*es, r) * place);
			rs->canvas_item_set_modulate(snap.item, Color(1, 1, 1, es->opacity));
		}
	}
}

void ViewTransitions::_build_visuals(HtmlView &p_view) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	if (!overlay_item.is_valid()) {
		overlay_item = rs->canvas_item_create();
		rs->canvas_item_set_parent(overlay_item, p_view.get_canvas_item());
	}
	for (Entry &e : entries) {
		e.group_item = rs->canvas_item_create();
		rs->canvas_item_set_parent(e.group_item, overlay_item);
		if (e.old_snapshot.item.is_valid()) {
			rs->canvas_item_set_parent(e.old_snapshot.item, e.group_item);
		}
		if (e.new_snapshot.item.is_valid()) {
			rs->canvas_item_set_parent(e.new_snapshot.item, e.group_item);
		}
	}
	rs->canvas_item_set_visible(overlay_item, true);
	// The page itself goes to a holder of its own, which stays hidden while the transition draws.
	content_holder = rs->canvas_item_create();
	rs->canvas_item_set_parent(content_holder, p_view.get_canvas_item());
	rs->canvas_item_set_visible(content_holder, false);
	p_view.painter.clear();
	p_view.paint_forced = true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Running

Ref<HtmlViewTransition> ViewTransitions::start(HtmlView &p_view, const Callable &p_update) {
	if (active) {
		_end(p_view, true, false); // A new transition skips the one that runs: it ends at once, in the state it is in. It updates next.
	}
	Ref<HtmlViewTransition> transition;
	transition.instantiate();
	transition->view_id = p_view.get_instance_id();
	if (update_running || p_view.dom.get_document_element() == INVALID_NODE) {
		// Called from its own update callback, or no document: the callback runs, nothing animates.
		if (p_update.is_valid()) {
			p_update.call();
		}
		transition->finished = true;
		transition->skipped = true;
		return transition;
	}
	p_view.update_now();

	// The old state.
	LocalVector<Named> before;
	const bool before_ok = _collect_named(p_view, before);
	entries.clear();
	Entry root;
	root.name = "root";
	root.is_root = true;
	const Vector2 view_size = p_view.get_size();
	const Vector2 scroll_before = p_view.document_scroll;
	if (before_ok) {
		root.has_old = true;
		root.old_viewport_rect = Rect2(Vector2(), view_size);
		_capture(p_view, before, -1, Rect2(Vector2(), view_size), root.old_snapshot);
		root.old_snapshot.rect = Rect2(Vector2(), view_size);
		entries.push_back(root);
		for (uint32_t i = 0; i < before.size(); i++) {
			Entry e;
			e.name = before[i].name;
			e.has_old = true;
			e.old_viewport_rect = Rect2(before[i].rect.position - scroll_before, before[i].rect.size);
			_capture(p_view, before, i, before[i].rect, e.old_snapshot);
			entries.push_back(e);
		}
	}

	// The change.
	update_running = true;
	if (p_update.is_valid()) {
		p_update.call();
	}
	update_running = false;
	transition->call_deferred(SNAME("emit_signal"), SNAME("update_callback_done"));
	p_view.update_now();

	// The new state.
	LocalVector<Named> after;
	const bool after_ok = before_ok && _collect_named(p_view, after);
	if (!after_ok) {
		// A name twice (or the document is gone): no transition, the page shows its new state.
		for (Entry &e : entries) {
			_free_snapshot(e.old_snapshot);
			_free_snapshot(e.new_snapshot);
		}
		entries.clear();
		RenderingServer *rs = RenderingServer::get_singleton();
		if (rs && overlay_item.is_valid()) {
			rs->free_rid(overlay_item);
		}
		overlay_item = RID();
		transition->finished = true;
		transition->skipped = true;
		return transition;
	}
	const Vector2 scroll_after = p_view.document_scroll;
	{
		Entry &r = entries[0];
		r.has_new = true;
		r.new_viewport_rect = Rect2(Vector2(), view_size);
		_capture(p_view, after, -1, Rect2(Vector2(), view_size), r.new_snapshot);
		r.new_snapshot.rect = Rect2(Vector2(), view_size);
	}
	for (uint32_t i = 0; i < after.size(); i++) {
		Entry *found = nullptr;
		for (Entry &e : entries) {
			if (!e.is_root && e.name == after[i].name) {
				found = &e;
			}
		}
		if (!found) {
			Entry e;
			e.name = after[i].name;
			entries.push_back(e);
			found = &entries[entries.size() - 1];
		}
		found->has_new = true;
		found->new_viewport_rect = Rect2(after[i].rect.position - scroll_after, after[i].rect.size);
		_capture(p_view, after, i, after[i].rect, found->new_snapshot);
	}
	PackedStringArray names;
	for (const Entry &e : entries) {
		names.push_back(e.name);
	}
	transition->names = names;

	// The pseudo-elements: rules, tree, style, snapshots in place.
	current = transition;
	active = true;
	frames = 0;
	sheet.instantiate();
	sheet->set_source(_make_sheet(p_view));
	_build_tree(p_view);
	p_view.sheets_dirty = true;
	_build_visuals(p_view);
	p_view.update_now();
	_sync_visuals(p_view);
	transition->call_deferred(SNAME("emit_signal"), SNAME("ready"));
	transition->ready_emitted = true;
	return transition;
}

void ViewTransitions::tick(HtmlView &p_view) {
	if (!active) {
		return;
	}
	_sync_visuals(p_view);
	frames++;
	if (frames < 2) {
		return;
	}
	for (const Entry &e : entries) {
		for (const NodeId n : { e.group, e.old_element, e.new_element }) {
			if (n != INVALID_NODE && p_view.dom.is_alive(n) && p_view.style_engine.node_has_running_animation(n)) {
				return;
			}
		}
	}
	_end(p_view, false, true);
}

void ViewTransitions::skip(HtmlView &p_view, HtmlViewTransition *p_transition) {
	if (active && current.ptr() == p_transition) {
		_end(p_view, true, true);
	} else if (!p_transition->finished) {
		p_transition->finished = true;
		p_transition->skipped = true;
		p_transition->emit_signal(SNAME("finished"));
	}
}

void ViewTransitions::_end(HtmlView &p_view, bool p_skipped, bool p_repaint) {
	Ref<HtmlViewTransition> transition = current;
	RenderingServer *rs = RenderingServer::get_singleton();
	if (overlay_root != INVALID_NODE && p_view.dom.is_alive(overlay_root)) {
		p_view.notify_subtree_removed(overlay_root);
		p_view.dom.destroy_subtree(overlay_root);
	}
	overlay_root = INVALID_NODE;
	for (Entry &e : entries) {
		_free_snapshot(e.old_snapshot);
		_free_snapshot(e.new_snapshot);
		if (rs && e.group_item.is_valid()) {
			rs->free_rid(e.group_item);
		}
	}
	entries.clear();
	if (rs) {
		if (overlay_item.is_valid()) {
			rs->free_rid(overlay_item);
		}
		if (content_holder.is_valid()) {
			rs->free_rid(content_holder);
		}
	}
	overlay_item = RID();
	content_holder = RID();
	sheet.unref();
	active = false;
	current.unref();
	// The page draws itself again, under the view's own item.
	p_view.painter.clear();
	p_view.paint_forced = true;
	p_view.sheets_dirty = true;
	p_view.queue_update();
	if (p_repaint) {
		// Draw the page into the view's own item now: the holder and the page's items under it are gone, and left to the next
		// frame's update the frame this ends in would show nothing at all (task 231).
		p_view._update(false);
	}
	if (transition.is_valid() && !transition->finished) {
		transition->finished = true;
		transition->skipped = p_skipped;
		transition->emit_signal(SNAME("finished"));
	}
}

void ViewTransitions::clear(HtmlView &p_view) {
	if (active) {
		overlay_root = INVALID_NODE; // The DOM is gone with the document.
		_end(p_view, true, false);
	}
}
