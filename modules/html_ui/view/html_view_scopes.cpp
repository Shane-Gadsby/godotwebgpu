/**************************************************************************/
/*  html_view_scopes.cpp                                                  */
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

// HtmlView, part three: focus scopes (inert, dialogs, focus groups, wrap), input actions, hold to confirm, device aware input
// prompts, and the gamepad comforts (stick scrolling, smooth scrolling, the virtual cursor, haptics).

#include "../dom/html_message.h"
#include "../dom/html_parser.h"
#include "../paint/display_list_builder.h"
#include "html_deprecation.h"
#include "html_view.h"

#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/input/input_map.h"
#include "core/string/translation_server.h"
#include "core/templates/hashfuncs.h"
#include "scene/main/node.h"
#include "scene/main/viewport.h"

using namespace HtmlUI;

namespace {
struct ScopeNames {
	AttrName inert{ "inert" }, open{ "open" }, dialog{ "dialog" }, autofocus{ "autofocus" }, hold_duration{ "hold-duration" }, hold_action{ "hold-action" }, data_shortcut{ "data-shortcut" };
	AttrName action{ "action" }, device{ "device" }, godot_input{ "godot-input" }, cursor_tag{ "godot-virtual-cursor" }, hidden{ "hidden" };
	AttrName class_attr{ "class" }, src{ "src" }, alt{ "alt" }, span{ "span" }, img{ "img" };
	AttrName glyph_kind{ "data-glyph-kind" }, glyph_family{ "data-glyph-family" }, glyph_token{ "data-glyph-token" }, glyph_label{ "data-glyph-label" };
	AttrName family{ "family" }, bindings{ "bindings" }, aria_hidden{ "aria-hidden" }, aria_label{ "aria-label" }, role{ "role" }, player{ "player" };
};
const ScopeNames &sn() {
	static ScopeNames n;
	return n;
}

const char *const ACTION_ACCEPT = "ui_accept";

struct HapticPreset {
	const char *name;
	float weak;
	float strong;
	float duration;
};
// The index is `-godot-haptic`'s keyword value (style/css_keyword_tables.h kw_haptic); 0 is none.
const HapticPreset haptic_presets[] = {
	{ "none", 0.0f, 0.0f, 0.0f },
	{ "tick", 0.35f, 0.0f, 0.03f },
	{ "light", 0.3f, 0.1f, 0.06f },
	{ "medium", 0.5f, 0.3f, 0.1f },
	{ "heavy", 0.2f, 0.9f, 0.18f },
	{ "rumble", 0.8f, 0.8f, 0.45f },
};
const int haptic_preset_count = sizeof(haptic_presets) / sizeof(haptic_presets[0]);

// Rotates a rectangle so that the direction of travel is +x (navigate_spatial() and the wrap search share it).
Rect2 rotate_for_direction(HtmlView::Direction p_direction, const Rect2 &r) {
	switch (p_direction) {
		case HtmlView::DIR_RIGHT:
			return r;
		case HtmlView::DIR_LEFT:
			return Rect2(Vector2(-(r.position.x + r.size.x), r.position.y), r.size);
		case HtmlView::DIR_DOWN:
			return Rect2(Vector2(r.position.y, r.position.x), Vector2(r.size.y, r.size.x));
		default: // up
			return Rect2(Vector2(-(r.position.y + r.size.y), r.position.x), Vector2(r.size.y, r.size.x));
	}
}
} // namespace

// Whether the node is in the document: its ancestors lead up to the document node (a detached subtree does not).
bool HtmlView::_in_document(NodeId p_node) const {
	return dom.is_alive(p_node) && dom.is_inclusive_ancestor(dom.get_document(), p_node);
}

const HtmlUI::ComputedStyle *HtmlView::_style_of(NodeId p_node) const {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT) {
		return nullptr;
	}
	return style_result.get(dom, p_node);
}

// ---------------------------------------------------------------------------------------------------------------------
// Inert and modal scopes

bool HtmlView::_is_inert(NodeId p_node) const {
	if (view_inert) {
		return true;
	}
	for (NodeId n = p_node; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		if ((dom.get(n).state & STATE_INERT) || dom.has_attribute(n, sn().inert)) {
			return true;
		}
	}
	return false;
}

bool HtmlView::_blocked_by_inert(const Vector2 &p_pos) {
	if (view_inert) {
		return true;
	}
	if (modals.is_empty() && inert_roots.is_empty()) {
		// The `inert` attribute needs the same walk, but only when something is laid out.
		const NodeId hit = _node_at(p_pos);
		return hit != INVALID_NODE && _is_inert(hit);
	}
	const NodeId hit = _node_at(p_pos);
	return hit != INVALID_NODE && _is_inert(hit);
}

NodeId HtmlView::_top_modal() const {
	for (int i = modals.size() - 1; i >= 0; i--) {
		if (_alive(modals[i].dialog)) {
			return modals[i].dialog.id;
		}
	}
	return INVALID_NODE;
}

void HtmlView::set_inert(bool p_inert) {
	if (view_inert == p_inert) {
		return;
	}
	view_inert = p_inert;
	if (p_inert) {
		if (_alive(focused)) {
			remembered_focus = focused;
			_set_focus(INVALID_NODE, false);
		}
		_hold_cancel(true);
		if (virtual_cursor_enabled && cursor_down) {
			cursor_down = false;
		}
	}
	_sync_scopes();
	if (!p_inert && _alive(remembered_focus) && !_alive(focused)) {
		update_now();
		if (_is_focusable(remembered_focus.id)) {
			_set_focus(remembered_focus.id, keyboard_modality || HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_GAMEPAD);
		}
	}
	queue_update();
}

// Marks the subtrees the modal dialog (or HtmlView.inert) leaves out as inert, and drops dialogs that were closed or removed
// behind the view's back. Runs at the start of every update, so elements added while a dialog is open are inert too.
void HtmlView::_sync_scopes() {
	_sync_popovers();
	// A dialog the page closed behind the view's back, by taking `open` away or by taking the element out of the document, closes
	// without a `close` event, as in Chrome (which fires none for either), but it still sounds its close: the player saw it go.
	for (int i = modals.size() - 1; i >= 0; i--) {
		const NodeRef &d = modals[i].dialog;
		if (!_alive(d) || !dom.has_attribute(d.id, sn().open) || !_in_document(d.id)) {
			if (_alive(d)) {
				dom.set_state(d.id, STATE_MODAL, false);
				dom.top_layer_remove(d.id);
				_sound_close_behind_back(d);
			}
			modals.remove_at(i);
		}
	}
	// The same for the dialogs opened with show(), which the view remembers for restoring the focus when they close.
	LocalVector<NodeId> gone;
	for (const KeyValue<NodeId, NodeRef> &kv : dialog_previous_focus) {
		if (!dom.is_alive(kv.key) || dom.get(kv.key).tag != sn().dialog || !dom.has_attribute(kv.key, sn().open) || !_in_document(kv.key)) {
			gone.push_back(kv.key);
		}
	}
	for (NodeId n : gone) {
		if (dom.is_alive(n)) {
			_sound_close_behind_back(_ref(n));
		}
		dialog_previous_focus.erase(n);
	}
	if (modals.is_empty() && !view_inert && inert_roots.is_empty()) {
		return;
	}
	LocalVector<NodeId> desired;
	const NodeId root = _root_element();
	if (view_inert) {
		if (root != INVALID_NODE) {
			desired.push_back(root);
		}
	} else if (!modals.is_empty()) {
		NodeId child = _top_modal();
		for (NodeId a = child != INVALID_NODE ? dom.get(child).parent : INVALID_NODE; a != INVALID_NODE && dom.is_alive(a); a = dom.get(a).parent) {
			for (NodeId s = dom.get(a).first_child; s != INVALID_NODE; s = dom.get(s).next_sibling) {
				if (s != child && dom.get(s).type == NODE_ELEMENT) {
					desired.push_back(s);
				}
			}
			child = a;
		}
	}
	LocalVector<NodeRef> keep;
	for (const NodeRef &r : inert_roots) {
		if (!_alive(r)) {
			continue;
		}
		bool wanted = false;
		for (NodeId n : desired) {
			if (n == r.id) {
				wanted = true;
				break;
			}
		}
		if (wanted) {
			keep.push_back(r);
		} else {
			dom.set_state(r.id, STATE_INERT, false);
		}
	}
	for (NodeId n : desired) {
		bool had = false;
		for (const NodeRef &r : keep) {
			if (r.id == n) {
				had = true;
				break;
			}
		}
		if (!had) {
			dom.set_state(n, STATE_INERT, true);
			keep.push_back(_ref(n));
		}
	}
	inert_roots = keep;
	if (_alive(focused) && _is_inert(focused.id)) {
		_set_focus(INVALID_NODE, false);
	}
	_players_sync_scopes();
}

// ---------------------------------------------------------------------------------------------------------------------
// Dialogs

bool HtmlView::dialog_is_open(NodeId p_dialog) const {
	return p_dialog != INVALID_NODE && dom.is_alive(p_dialog) && dom.get(p_dialog).tag == sn().dialog && dom.has_attribute(p_dialog, sn().open);
}

bool HtmlView::dialog_is_modal(NodeId p_dialog) const {
	for (const ModalEntry &m : modals) {
		if (_alive(m.dialog) && m.dialog.id == p_dialog) {
			return true;
		}
	}
	return false;
}

String HtmlView::dialog_get_return_value(NodeId p_dialog) const {
	if (!rare.is_made()) {
		return String();
	}
	HashMap<NodeId, String>::ConstIterator it = rare->dialog_return_values.find(p_dialog);
	return it ? it->value : String();
}

void HtmlView::dialog_set_return_value(NodeId p_dialog, const String &p_value) {
	rare.make().dialog_return_values[p_dialog] = p_value;
}

void HtmlView::dialog_show(NodeId p_dialog, bool p_modal) {
	ERR_FAIL_COND_MSG(p_dialog == INVALID_NODE || !dom.is_alive(p_dialog) || dom.get(p_dialog).tag != sn().dialog, "show() and show_modal() are for <dialog> elements.");
	if (dialog_is_open(p_dialog)) {
		if (p_modal && !dialog_is_modal(p_dialog)) {
			WARN_PRINT(html_author_message(base_path, 0, 0, "<dialog>", "show_modal() on a dialog that is already open as a non-modal one does nothing.", "Close it first (close()), then call show_modal()."));
		}
		return;
	}
	const NodeRef previous = _alive(focused) ? focused : NodeRef();
	dom.set_attribute(p_dialog, sn().open, String());
	if (p_modal) {
		ModalEntry entry;
		entry.dialog = _ref(p_dialog);
		entry.previous_focus = previous;
		modals.push_back(entry);
		dom.set_state(p_dialog, STATE_MODAL, true);
		dom.top_layer_add(p_dialog);
	} else {
		dialog_previous_focus[p_dialog] = previous;
	}
	queue_update();
	_sync_scopes();
	update_now();
	_ui_sound(ComputedStyle::SOUND_OPEN, p_dialog);
	ui_sound.quiet_focus = true; // the open sound is the cue, not a focus move on top of it
	_dialog_focus_into(p_dialog);
	ui_sound.quiet_focus = false;
}

// The dialog focusing steps (HTML Standard): the first `autofocus` element inside, else the first focusable one.
void HtmlView::_dialog_focus_into(NodeId p_dialog) {
	NodeId target = INVALID_NODE;
	for (NodeId n = dom.next_in_tree_order(p_dialog, p_dialog); n != INVALID_NODE; n = dom.next_in_tree_order(n, p_dialog)) {
		if (dom.get(n).type == NODE_ELEMENT && dom.has_attribute(n, sn().autofocus) && _is_focusable(n)) {
			target = n;
			break;
		}
	}
	if (target == INVALID_NODE) {
		LocalVector<NodeId> order;
		_collect_focusable(true, order);
		for (NodeId n : order) {
			if (dom.is_inclusive_ancestor(p_dialog, n)) {
				target = n;
				break;
			}
		}
	}
	if (target != INVALID_NODE) {
		focus_node(target, keyboard_modality || HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_GAMEPAD);
		scroll_node_into_view(target);
	} else if (_alive(focused) && !dom.is_inclusive_ancestor(p_dialog, focused.id)) {
		_set_focus(INVALID_NODE, false);
	}
}

void HtmlView::dialog_close(NodeId p_dialog, const String *p_return_value) {
	if (!dialog_is_open(p_dialog)) {
		return;
	}
	if (p_return_value) {
		rare.make().dialog_return_values[p_dialog] = *p_return_value;
	}
	_ui_sound(ComputedStyle::SOUND_CLOSE, p_dialog);
	NodeRef previous;
	bool found = false;
	for (int i = 0; i < modals.size(); i++) {
		if (_alive(modals[i].dialog) && modals[i].dialog.id == p_dialog) {
			previous = modals[i].previous_focus;
			modals.remove_at(i);
			found = true;
			break;
		}
	}
	if (!found) {
		HashMap<NodeId, NodeRef>::Iterator it = dialog_previous_focus.find(p_dialog);
		if (it) {
			previous = it->value;
			dialog_previous_focus.remove(it);
		}
	}
	dom.set_state(p_dialog, STATE_MODAL, false);
	dom.top_layer_remove(p_dialog);
	dom.remove_attribute(p_dialog, sn().open);
	const bool focus_inside = _alive(focused) && dom.is_inclusive_ancestor(p_dialog, focused.id);
	if (focus_inside) {
		_set_focus(INVALID_NODE, false);
	}
	_sync_scopes();
	queue_update();
	update_now();
	// Focus goes back to where it was, unless the page already moved it somewhere else on its own.
	if (_alive(previous) && !_alive(focused) && _is_focusable(previous.id)) {
		ui_sound.quiet_focus = true;
		focus_node(previous.id, keyboard_modality || HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_GAMEPAD);
		ui_sound.quiet_focus = false;
	}
	Ref<HtmlEvent> ev = _new_event("close", p_dialog, false, false);
	ev->return_value = dialog_get_return_value(p_dialog);
	dispatch_event(ev, p_dialog);
}

bool HtmlView::request_cancel() {
	const NodeId top = _popover_cancel_target();
	if (top != INVALID_NODE && !(dom.get(top).state & STATE_MODAL)) {
		popover_hide(top); // an auto popover above the modal dialog (or above everything) closes first
		return true;
	}
	const NodeId d = _top_modal();
	if (d != INVALID_NODE) {
		Ref<HtmlEvent> ev = _new_event("cancel", d, false, true);
		if (dispatch_event(ev, d)) {
			dialog_close(d);
		}
		return true;
	}
	const NodeId root = _root_element();
	if (root == INVALID_NODE) {
		return false;
	}
	Ref<HtmlEvent> ev = _new_event("cancel", root, false, true);
	return !dispatch_event(ev, root); // prevented: something handled it
}

// ---------------------------------------------------------------------------------------------------------------------
// Focus groups and wrapping

NodeId HtmlView::_group_of(NodeId p_node) const {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return INVALID_NODE;
	}
	for (NodeId n = dom.get(p_node).parent; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		const ComputedStyle *st = _style_of(n);
		if (st && (st->focus_group & ComputedStyle::FOCUS_GROUP)) {
			return n;
		}
	}
	return INVALID_NODE;
}

NodeId HtmlView::_wrap_container_of(NodeId p_node) const {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return INVALID_NODE;
	}
	for (NodeId n = dom.get(p_node).parent; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		const ComputedStyle *st = _style_of(n);
		if (st && st->focus_wrap) {
			return n;
		}
	}
	return INVALID_NODE;
}

void HtmlView::_remember_group_focus(NodeId p_node) {
	for (NodeId n = dom.get(p_node).parent; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		const ComputedStyle *st = _style_of(n);
		if (st && (st->focus_group & ComputedStyle::FOCUS_GROUP)) {
			rare.make().group_memory[n] = _ref(p_node);
		}
	}
}

// When moving focus from p_from into a focus group it is not in yet, the group's remembered child takes the focus instead of
// the element the search found (the outermost group first).
NodeId HtmlView::_entry_redirect(NodeId p_from, NodeId p_to) const {
	LocalVector<NodeId> groups;
	for (NodeId n = dom.get(p_to).parent; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		const ComputedStyle *st = _style_of(n);
		if (st && (st->focus_group & ComputedStyle::FOCUS_GROUP)) {
			groups.push_back(n);
		}
	}
	for (int i = (int)groups.size() - 1; i >= 0; i--) {
		const NodeId g = groups[i];
		if (p_from != INVALID_NODE && dom.is_inclusive_ancestor(g, p_from)) {
			continue;
		}
		HashMap<NodeId, NodeRef>::ConstIterator it = rare.is_made() ? rare->group_memory.find(g) : HashMap<NodeId, NodeRef>::ConstIterator();
		if (it && _alive(it->value) && dom.is_inclusive_ancestor(g, it->value.id) && _is_focusable(it->value.id)) {
			return it->value.id;
		}
	}
	return p_to;
}

// The element of p_container on the far side from the direction of travel, for focus that runs off the container's edge: among the
// focusable descendants strictly behind p_from, the farthest back; ties go to the one nearest p_from across the direction.
NodeId HtmlView::_wrap_target(NodeId p_container, NodeId p_from, Direction p_direction) const {
	LocalVector<NodeId> candidates;
	_collect_focusable(false, candidates);
	const Rect2 cur = rotate_for_direction(p_direction, _focus_rect(p_from));
	const float cur_center = cur.position.x + cur.size.x * 0.5f;
	const float cur_cross = cur.position.y + cur.size.y * 0.5f;
	auto usable = [&](NodeId n, Rect2 &r_rect) {
		if (n == p_from || !dom.is_inclusive_ancestor(p_container, n) || n == p_container || dom.is_inclusive_ancestor(n, p_from) || dom.is_inclusive_ancestor(p_from, n)) {
			return false;
		}
		r_rect = rotate_for_direction(p_direction, _focus_rect(n));
		return r_rect.size.x > 0.0f && r_rect.size.y > 0.0f;
	};
	float min_along = Math::INF;
	Rect2 r;
	for (NodeId n : candidates) {
		if (usable(n, r) && r.position.x + r.size.x * 0.5f < cur_center - 0.5f) {
			min_along = MIN(min_along, r.position.x + r.size.x * 0.5f);
		}
	}
	if (min_along == Math::INF) {
		return INVALID_NODE;
	}
	NodeId best = INVALID_NODE;
	float best_cross = 0.0f;
	for (NodeId n : candidates) {
		if (!usable(n, r)) {
			continue;
		}
		const float along = r.position.x + r.size.x * 0.5f;
		if (along > min_along + 2.0f || along >= cur_center - 0.5f) {
			continue;
		}
		const float cross = Math::abs(r.position.y + r.size.y * 0.5f - cur_cross);
		if (best == INVALID_NODE || cross < best_cross) {
			best = n;
			best_cross = cross;
		}
	}
	return best;
}

// Spatial navigation with groups, wrapping and remembered focus. r_trapped: nothing moved, but the move must not leave the
// view's focus scope either (a modal dialog, or a group with no exit that way), so the caller consumes the input.
bool HtmlView::_spatial_impl(Direction p_direction, bool &r_trapped) {
	update_now();
	keyboard_modality = true;
	r_trapped = false;
	LocalVector<NodeId> candidates;
	_collect_focusable(false, candidates);
	if (candidates.is_empty()) {
		r_trapped = !modals.is_empty();
		return false;
	}
	if (!_alive(focused)) {
		// Nothing focused yet: start at the first element of the tab order, or the first focusable one.
		LocalVector<NodeId> order;
		_collect_focusable(true, order);
		const NodeId first = order.is_empty() ? candidates[0] : order[0];
		_set_focus(first, true);
		scroll_node_into_view(first);
		return true;
	}
	const NodeId f = focused.id;
	// nav-up, nav-down, nav-left, nav-right: the author's answer for this element and direction replaces the guess. A target that is
	// missing, hidden, disabled or inert (a modal is open) is no answer: the direction goes on by position.
	if (const ComputedStyle *fs = _style_of(f)) {
		const StringName &to = fs->scroll_anchor().nav_target.v[p_direction];
		if (to != StringName()) {
			const NodeId target = dom.get_referenced_element(f, to);
			if (target != INVALID_NODE && target != f && candidates.find(target) >= 0) {
				const NodeId entered = _entry_redirect(f, target);
				_set_focus(entered, true);
				scroll_node_into_view(entered);
				return true;
			}
		}
	}
	const Rect2 cur = rotate_for_direction(p_direction, _focus_rect(f));
	const int axis = (p_direction == DIR_LEFT || p_direction == DIR_RIGHT) ? 0 : 1;
	const float sign = (p_direction == DIR_RIGHT || p_direction == DIR_DOWN) ? 1.0f : -1.0f;
	// A box the player scrolls (overflow: auto or scroll with something to scroll to): what it does not show is not in sight.
	auto is_scroller = [&](BoxId b) {
		const Box &box = layout_tree.boxes[b];
		if (!box.style || box.anonymous) {
			return false;
		}
		const Vector2 max_scroll = _max_scroll(b);
		return (max_scroll.x > 0.0f && (box.style->overflow_x == OVERFLOW_AUTO || box.style->overflow_x == OVERFLOW_SCROLL)) ||
				(max_scroll.y > 0.0f && (box.style->overflow_y == OVERFLOW_AUTO || box.style->overflow_y == OVERFLOW_SCROLL));
	};
	auto box_of = [&](NodeId n) {
		NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(n);
		return it ? it->value : INVALID_BOX;
	};
	auto port_of = [&](BoxId b) {
		Rect2 r = layout_tree.boxes[b].scrollport_rect();
		r.position -= _scroll_of_ancestors(b);
		return r;
	};
	// Whether a candidate shows in every scroll container between it and p_stop (which is left out).
	auto shows = [&](NodeId n, BoxId p_stop) {
		const BoxId own = box_of(n);
		if (own == INVALID_BOX) {
			return true;
		}
		const Rect2 r = _focus_rect(n);
		for (BoxId b = layout_tree.boxes[own].parent; b != INVALID_BOX && b != 0 && b != p_stop; b = layout_tree.boxes[b].parent) {
			if (is_scroller(b) && !port_of(b).intersects(r)) {
				return false;
			}
		}
		return true;
	};
	// The score of a candidate that lies in the direction of travel: the smallest distance along it, plus a penalty for sideways
	// offset, minus a bonus for overlapping the current element's extent. False when it does not lie that way.
	auto score_of = [&](NodeId n, float &r_score) {
		if (n == f || dom.is_inclusive_ancestor(n, f) || dom.is_inclusive_ancestor(f, n)) {
			return false;
		}
		const Rect2 c = rotate_for_direction(p_direction, _focus_rect(n));
		if (c.size.x <= 0.0f || c.size.y <= 0.0f) {
			return false;
		}
		const float cur_end = cur.position.x + cur.size.x;
		const float c_end = c.position.x + c.size.x;
		if (!(c.position.x + c.size.x * 0.5f > cur.position.x + cur.size.x * 0.5f + 0.5f) || c_end <= cur_end - 0.5f) {
			return false;
		}
		const float along = MAX(0.0f, c.position.x - cur_end);
		const float gap = MAX(0.0f, MAX(c.position.y - (cur.position.y + cur.size.y), cur.position.y - (c.position.y + c.size.y)));
		const float overlap = MAX(0.0f, MIN(c.position.y + c.size.y, cur.position.y + cur.size.y) - MAX(c.position.y, cur.position.y));
		const float center_dy = Math::abs((c.position.y + c.size.y * 0.5f) - (cur.position.y + cur.size.y * 0.5f));
		r_score = along + gap * 3.0f + center_dy * 0.5f - overlap * 0.25f;
		return true;
	};
	// A scroll container that must be scrolled a line before anything else happens (set by pick()).
	BoxId scroll_box = INVALID_BOX;
	// The best candidate in the direction of travel. p_inside limits the search to a subtree, p_outside leaves one out.
	// The scroll containers around the focus come first, innermost outwards (the CSS Spatial Navigation order): their own
	// elements, scrolled to when need be, and they are left only once they are at their end.
	auto pick = [&](NodeId p_inside, NodeId p_outside) {
		scroll_box = INVALID_BOX;
		auto allowed = [&](NodeId n) {
			return (p_inside == INVALID_NODE || dom.is_inclusive_ancestor(p_inside, n)) && (p_outside == INVALID_NODE || !dom.is_inclusive_ancestor(p_outside, n));
		};
		const BoxId focus_box = box_of(f);
		for (BoxId b = focus_box == INVALID_BOX ? INVALID_BOX : layout_tree.boxes[focus_box].parent; b != INVALID_BOX && b != 0; b = layout_tree.boxes[b].parent) {
			const NodeId container = layout_tree.boxes[b].node;
			if (container == INVALID_NODE || !is_scroller(b) || _max_scroll(b)[axis] <= 0.0f) {
				continue; // (it does not scroll that way: it is no edge to stop at)
			}
			NodeId best = INVALID_NODE;
			float best_score = 0.0f;
			bool best_shows = false;
			bool any = false;
			for (NodeId n : candidates) {
				float score = 0.0f;
				if (!dom.is_inclusive_ancestor(container, n) || !score_of(n, score)) {
					continue;
				}
				any = true;
				const bool in_sight = shows(n, b);
				if (allowed(n) && (best == INVALID_NODE || (in_sight && !best_shows) || (in_sight == best_shows && score < best_score))) {
					best = n;
					best_score = score;
					best_shows = in_sight;
				}
			}
			const uint8_t overflow = axis == 0 ? layout_tree.boxes[b].style->overflow_x : layout_tree.boxes[b].style->overflow_y;
			const float at = scroller.destination(*this, b)[axis];
			const bool more = (overflow == OVERFLOW_AUTO || overflow == OVERFLOW_SCROLL) && (sign > 0.0f ? at < _max_scroll(b)[axis] - 0.5f : at > 0.5f);
			if (best != INVALID_NODE) {
				// More than a screenful of the container past its edge: read towards it, do not jump.
				const Rect2 port = rotate_for_direction(p_direction, port_of(b));
				if (more && rotate_for_direction(p_direction, _focus_rect(best)).position.x > port.position.x + port.size.x * 2.0f) {
					scroll_box = b;
					return INVALID_NODE;
				}
				return best;
			}
			if (more && !any) {
				scroll_box = b;
				return INVALID_NODE;
			}
		}
		// Outside them: what shows before what is scrolled out of a panel. A panel that shows none of its elements still offers
		// them, or they could not be reached from this side.
		NodeId best = INVALID_NODE;
		float best_score = 0.0f;
		bool best_shows = false;
		for (NodeId n : candidates) {
			float score = 0.0f;
			if (!allowed(n) || !score_of(n, score)) {
				continue;
			}
			bool in_sight = shows(n, INVALID_BOX);
			if (!in_sight) {
				const BoxId own = box_of(n);
				BoxId panel = layout_tree.boxes[own].parent;
				while (panel != INVALID_BOX && panel != 0 && !(is_scroller(panel) && !port_of(panel).intersects(_focus_rect(n)))) {
					panel = layout_tree.boxes[panel].parent;
				}
				bool offers_another = false;
				const NodeId container = panel == INVALID_BOX || panel == 0 ? INVALID_NODE : layout_tree.boxes[panel].node;
				for (uint32_t i = 0; container != INVALID_NODE && !offers_another && i < candidates.size(); i++) {
					offers_another = dom.is_inclusive_ancestor(container, candidates[i]) && shows(candidates[i], INVALID_BOX);
				}
				in_sight = !offers_another;
			}
			if (best == INVALID_NODE || (in_sight && !best_shows) || (in_sight == best_shows && score < best_score)) {
				best = n;
				best_score = score;
				best_shows = in_sight;
			}
		}
		return best;
	};
	auto scroll_a_line = [&]() {
		Vector2 delta;
		delta[axis] = sign * 40.0f; // Chrome's line step, as the arrow keys scroll
		scroller.scroll_by(*this, scroll_box, delta, HtmlUI::ScrollController::SOURCE_KEY);
		return true;
	};

	NodeId best = INVALID_NODE;
	const NodeId group = _group_of(f);
	bool group_trapped = false;
	if (group != INVALID_NODE) {
		best = pick(group, INVALID_NODE);
		if (scroll_box != INVALID_BOX) {
			return scroll_a_line();
		}
		if (best == INVALID_NODE) {
			const ComputedStyle *gs = _style_of(group);
			const uint8_t exit_bit = p_direction == DIR_UP ? ComputedStyle::FOCUS_GROUP_EXIT_UP : (p_direction == DIR_DOWN ? ComputedStyle::FOCUS_GROUP_EXIT_DOWN : (p_direction == DIR_LEFT ? ComputedStyle::FOCUS_GROUP_EXIT_LEFT : ComputedStyle::FOCUS_GROUP_EXIT_RIGHT));
			if (gs && (gs->focus_group & exit_bit)) {
				best = pick(INVALID_NODE, group);
			} else {
				group_trapped = true;
			}
		}
	} else {
		best = pick(INVALID_NODE, INVALID_NODE);
	}
	if (scroll_box != INVALID_BOX) {
		return scroll_a_line();
	}
	r_trapped = group_trapped;

	// A wrapping container keeps focus: running off its edge goes to its far side instead of leaving.
	const NodeId wrap = _wrap_container_of(f);
	if (wrap != INVALID_NODE && (best == INVALID_NODE || !dom.is_inclusive_ancestor(wrap, best)) && (!group_trapped || dom.is_inclusive_ancestor(group, wrap))) {
		const NodeId target = _wrap_target(wrap, f, p_direction);
		if (target != INVALID_NODE) {
			_set_focus(target, true);
			scroll_node_into_view(target);
			r_trapped = false;
			return true;
		}
	}
	if (best == INVALID_NODE) {
		r_trapped = r_trapped || !modals.is_empty();
		return false;
	}
	best = _entry_redirect(f, best);
	_set_focus(best, true);
	scroll_node_into_view(best);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Actions

Ref<HtmlEvent> HtmlView::_new_action_event(const String &p_type, NodeId p_target, const StringName &p_action, float p_strength, bool p_echo, const Ref<InputEvent> &p_input) const {
	Ref<HtmlEvent> ev = _new_event(p_type, p_target, true, p_type == "action");
	ev->action = String(p_action);
	ev->strength = p_strength;
	ev->repeat = p_echo;
	ev->input_event = p_input;
	Ref<InputEventWithModifiers> mods = p_input;
	if (mods.is_valid()) {
		ev->set_modifiers_from(mods);
	}
	return ev;
}

void HtmlView::note_input_event(const Ref<InputEvent> &p_event) {
	if (HtmlInputDevice::note_event(p_event)) {
		queue_update();
	}
}

void HtmlView::input(const Ref<InputEvent> &p_event) {
	_catch_up();
	// (another player's pad does not change the device the first player's prompts and focus rings follow)
	if (device_players.is_empty() || _player_of_event(p_event) == 0) {
		note_input_event(p_event);
	}
	if (layout_tree.layer_active) {
		_popup_layer_outside_press(p_event);
	}
	// A pad that was given to a player (set_player_device()) drives that player's focus whether or not the view has Godot's focus, and
	// is not heard by anything else: its events are the player's.
	if (!device_players.is_empty() && !view_inert && (!is_inside_tree() || is_visible_in_tree())) {
		const int player = _player_of_event(p_event);
		if (player != 0) {
			if (input_tap) {
				input_tap(this, p_event); // a recorder takes the pad's event with its player (HtmlView::get_event_player)
			}
			_player_input(player, p_event);
			if (is_inside_tree()) {
				get_viewport()->set_input_as_handled();
			}
		}
	}
}

bool HtmlView::dispatch_action(const StringName &p_action, bool p_pressed, bool p_echo, float p_strength, const Ref<InputEvent> &p_event) {
	actions_down[p_action] = p_pressed;
	_rouse();
	return _on_action(p_action, p_pressed, p_echo, p_strength, p_event);
}

void HtmlView::focus_first(bool p_visible) {
	update_now();
	if (_alive(focused) || _is_inert(_root_element())) {
		return;
	}
	NodeId target = INVALID_NODE;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type == NODE_ELEMENT && dom.has_attribute(n, sn().autofocus) && _is_focusable(n)) {
			target = n;
			break;
		}
	}
	if (target == INVALID_NODE) {
		LocalVector<NodeId> order;
		_collect_focusable(true, order);
		if (!order.is_empty()) {
			target = order[0];
		}
	}
	if (target != INVALID_NODE) {
		focus_node(target, p_visible);
		scroll_node_into_view(target);
	}
}

// Focus arrives at the view from a Control (Tab into it, a script's grab_focus()): something in the page takes it, so the keys and the pad
// have a place to start: the `autofocus` element, else the first one of the tab order. A click does not come here (the press picks its own
// element, and Godot hides the focus ring for it); nor does the view's own first focus (its screen asks focus_first() itself).
void HtmlView::_focus_on_entry() {
	Input *input = Input::get_singleton();
	if (!is_inside_tree() || !has_focus(true) || (input && input->is_mouse_button_pressed(MouseButton::LEFT))) {
		return;
	}
	// The ring shows after Tab, and for a pad or a finger; a script's grab_focus() with the mouse and keyboard in use leaves it for the first key.
	const bool tabbed = input && (input->is_action_pressed("ui_focus_next") || input->is_action_pressed("ui_focus_prev"));
	focus_first(tabbed || HtmlInputDevice::get_device() != HtmlInputDevice::DEVICE_KEYBOARD);
}

bool HtmlView::route_action(const StringName &p_action, bool p_pressed, float p_strength, bool p_echo, int p_player) {
	ERR_FAIL_INDEX_V(p_player, MAX_PLAYERS, false);
	PlayerScope scope(*this, p_player);
	actions_down[p_action] = p_pressed;
	_rouse();
	return _on_action(p_action, p_pressed, p_echo, p_strength, Ref<InputEvent>());
}

// The bottom face button clicks where the virtual cursor is.
bool HtmlView::_cursor_joy_click(const Ref<InputEvent> &p_event) {
	if (!virtual_cursor_enabled || HtmlInputDevice::get_device() != HtmlInputDevice::DEVICE_GAMEPAD) {
		return false;
	}
	Ref<InputEventJoypadButton> jb = p_event;
	if (jb.is_null() || jb->get_button_index() != JoyButton::A) {
		return false;
	}
	if (cursor_down != jb->is_pressed()) {
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_button_index(MouseButton::LEFT);
		mb->set_position(cursor_pos);
		mb->set_global_position(cursor_pos);
		mb->set_pressed(jb->is_pressed());
		cursor_down = jb->is_pressed();
		_mouse_button(mb);
	}
	return true;
}

// Turns one input event into the InputMap actions it presses or releases and routes each (the stack does the same for the
// screen under it). True when a handler took one of them.
bool HtmlView::_route_input_actions(const Ref<InputEvent> &p_event) {
	if (view_inert || p_event.is_null()) {
		return false;
	}
	InputMap *map = InputMap::get_singleton();
	if (!map) {
		return false;
	}
	const InputEvent *raw = p_event.ptr(); // (a class test by cast: is_class() with a name makes a StringName for each)
	const bool relevant = Object::cast_to<InputEventKey>(raw) || Object::cast_to<InputEventJoypadButton>(raw) || Object::cast_to<InputEventJoypadMotion>(raw) || Object::cast_to<InputEventMouseButton>(raw) || Object::cast_to<InputEventScreenTouch>(raw) || Object::cast_to<InputEventAction>(raw);
	if (!relevant) {
		return false;
	}
	bool consumed = false;
	Vector<StringName> names;
	HtmlInputDevice::actions_for_event(p_event, names);
	for (const StringName &name : names) {
		const bool now = p_event->is_action(name) ? p_event->is_action_pressed(name, true) : p_event->is_pressed();
		const bool was = actions_down.has(name) && actions_down[name];
		bool echo = false;
		if (now && was) {
			if (!p_event->is_echo()) {
				continue; // a held stick keeps sending motion: not a new press
			}
			echo = true;
		} else if (!now && !was) {
			continue;
		}
		actions_down[name] = now;
		if (_on_action(name, now, echo, p_event->is_action(name) ? p_event->get_action_strength(name) : (now ? 1.0f : 0.0f), p_event)) {
			consumed = true;
		}
	}
	return consumed;
}

// ui_html_typewriter_accept when the project defines it (a game that keeps ui_accept for something else), otherwise ui_accept.
bool HtmlView::_is_typewriter_accept(const StringName &p_action) const {
	static const StringName custom("ui_html_typewriter_accept");
	InputMap *map = InputMap::get_singleton();
	if (map && map->has_action(custom)) {
		return p_action == custom;
	}
	return String(p_action) == ACTION_ACCEPT;
}

bool HtmlView::_on_action(const StringName &p_action, bool p_pressed, bool p_echo, float p_strength, const Ref<InputEvent> &p_event) {
	if (view_inert) {
		return false;
	}
	update_now();
	NodeId target = _alive(focused) ? focused.id : _top_modal();
	if (target == INVALID_NODE) {
		target = dom.get_body();
	}
	if (target == INVALID_NODE) {
		target = _root_element();
	}
	if (target == INVALID_NODE) {
		return false;
	}
	if (!p_pressed) {
		Ref<HtmlEvent> ev = _new_action_event("actionup", target, p_action, p_strength, false, p_event);
		dispatch_event(ev, target);
		_hold_release(false, p_action);
		if (virtual_cursor_enabled && cursor_down && String(p_action) == ACTION_ACCEPT) {
			cursor_down = false;
			Ref<InputEventMouseButton> mb;
			mb.instantiate();
			mb->set_button_index(MouseButton::LEFT);
			mb->set_position(cursor_pos);
			mb->set_global_position(cursor_pos);
			mb->set_pressed(false);
			_mouse_button(mb);
			return true;
		}
		return ev->propagation_stopped;
	}
	Ref<HtmlEvent> ev = _new_action_event("action", target, p_action, p_strength, p_echo, p_event);
	const bool allowed = dispatch_event(ev, target);
	if (!allowed || ev->propagation_stopped) {
		return true;
	}
	if (p_echo) {
		return false;
	}
	// Built-in behaviour of what no handler took.
	if (virtual_cursor_enabled && HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_GAMEPAD && String(p_action) == ACTION_ACCEPT) {
		cursor_down = true;
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_button_index(MouseButton::LEFT);
		mb->set_position(cursor_pos);
		mb->set_global_position(cursor_pos);
		mb->set_pressed(true);
		_mouse_button(mb);
		return true;
	}
	// The accept of a dialogue: a typewriter that is still typing, or waiting for it, takes the press, and nothing else does (the
	// focused button is not also activated); with none running it goes on to whatever accept does.
	if (typewriter_accept && rare.is_made() && rare->text_fx.has_running() && _is_typewriter_accept(p_action) && rare->text_fx.advance_all(*this)) {
		return true;
	}
	if (String(p_action) == "html_ui_context_menu") {
		_fire_context_menu_from_input();
		return true;
	}
	// An element that asks to be held for this action (hold-action), and the first one that takes it as its shortcut (data-shortcut).
	NodeId shortcut_target = INVALID_NODE;
	const bool wants_shortcut = _action_can_be_shortcut(p_action, p_event);
	if (!hold.active || wants_shortcut) {
		const NodeId scope = _top_modal();
		const NodeId start = scope != INVALID_NODE ? scope : dom.get_document();
		for (NodeId n = dom.next_in_tree_order(start, start); n != INVALID_NODE; n = dom.next_in_tree_order(n, start)) {
			if (dom.get(n).type != NODE_ELEMENT) {
				continue;
			}
			const String *wanted = hold.active ? nullptr : dom.get_attribute(n, sn().hold_action);
			const String *shortcut = shortcut_target == INVALID_NODE && wants_shortcut ? dom.get_attribute(n, sn().data_shortcut) : nullptr;
			const bool holds = wanted && StringName(wanted->strip_edges()) == p_action;
			const bool shortcuts = shortcut && StringName(shortcut->strip_edges()) == p_action;
			if (!holds && !shortcuts) {
				continue;
			}
			if (_is_inert(n) || !layout_tree.node_to_box.has(n)) {
				continue;
			}
			if (holds && _hold_start(n, p_action, false)) {
				return true;
			}
			if (shortcuts && !_is_disabled_control(n)) {
				shortcut_target = n;
				if (hold.active) {
					break; // nothing else to look for
				}
			}
		}
	}
	if (String(p_action) == "ui_cancel" && Widgets::pad_cancel(*this)) {
		return true; // a splitter the pad had hold of is let go
	}
	if (String(p_action) == "ui_cancel" && _popover_cancel_target() != INVALID_NODE) {
		cancel_handled_event = p_event.ptr();
		request_cancel();
		return true;
	}
	if (shortcut_target != INVALID_NODE) {
		// An element that holds to confirm starts its hold, released with the action; any other is clicked, as a press of it would.
		if (_hold_duration_of(shortcut_target) > 0.0f) {
			return _hold_start(shortcut_target, p_action, false);
		}
		// With focus_visible_keys limited, a game's shortcut key is not the keyboard in use either.
		const Ref<InputEventKey> pressed = p_event;
		_activate(shortcut_target, pressed.is_valid() && (focus_visible_keys == FOCUS_VISIBLE_KEYS_ANY || _key_shows_focus_ring(pressed)));
		return true;
	}
	return false;
}

// data-shortcut="<action>": whether a press of this action may press an element. The view's own steering is not up for hire
// (accept activates the focused element, the arrows and Tab move the focus, the page keys scroll), and a focused text field
// keeps the keys it types with. A page that wants either calls preventDefault() on the `action` event, which comes first.
bool HtmlView::_action_can_be_shortcut(const StringName &p_action, const Ref<InputEvent> &p_event) const {
	static const char *const OWN[] = { "ui_accept", "ui_select", "ui_up", "ui_down", "ui_left", "ui_right", "ui_focus_next", "ui_focus_prev", "ui_page_up", "ui_page_down", "ui_home", "ui_end", "html_ui_page_previous", "html_ui_page_next", "html_ui_context_menu" };
	const String name = p_action;
	for (const char *own : OWN) {
		if (name == own) {
			return false;
		}
	}
	if (name.begins_with("ui_text_")) {
		return false; // editing actions mean something only inside a field
	}
	Ref<InputEventKey> key = p_event;
	if (key.is_valid() && _alive(focused) && _is_text_input(focused.id) && !(key->is_ctrl_pressed() || key->is_alt_pressed() || key->is_meta_pressed())) {
		const int code = (int)key->get_keycode();
		const bool printable = code >= 0x20 && code <= 0x7E;
		switch (key->get_keycode()) {
			case Key::BACKSPACE:
			case Key::KEY_DELETE:
			case Key::ENTER:
			case Key::KP_ENTER:
			case Key::LEFT:
			case Key::RIGHT:
			case Key::UP:
			case Key::DOWN:
			case Key::HOME:
			case Key::END:
			case Key::PAGEUP:
			case Key::PAGEDOWN:
				return false;
			default:
				return !printable;
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Hold to confirm

float HtmlView::_hold_duration_of(NodeId p_node) const {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT || _is_disabled_control(p_node)) {
		return 0.0f;
	}
	const ComputedStyle *st = _style_of(p_node);
	if (st && st->game().hold_duration > 0.0f) {
		return st->game().hold_duration;
	}
	const String *attr = dom.get_attribute(p_node, sn().hold_duration);
	if (attr) {
		const String text = attr->strip_edges().to_lower();
		if (text.ends_with("ms")) {
			return MAX(0.0f, (float)text.substr(0, text.length() - 2).to_float() / 1000.0f);
		}
		if (text.ends_with("s")) {
			return MAX(0.0f, (float)text.substr(0, text.length() - 1).to_float());
		}
		return MAX(0.0f, (float)text.to_float());
	}
	if (dom.has_attribute(p_node, sn().hold_action)) {
		return 1.0f; // asked to be held but named no time
	}
	return 0.0f;
}

void HtmlView::_set_hold_progress(NodeId p_node, float p_progress) {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return;
	}
	style_engine.set_inline_property(dom, p_node, SNAME("--hold-progress"), String::num(p_progress, 3));
	queue_update();
}

bool HtmlView::_hold_start(NodeId p_node, const StringName &p_action, bool p_mouse) {
	if (hold.active) {
		return false;
	}
	const float duration = _hold_duration_of(p_node);
	if (duration <= 0.0f) {
		return false;
	}
	Ref<HtmlEvent> ev = _new_event("holdstart", p_node, true, true);
	ev->action = String(p_action);
	ev->progress = 0.0f;
	if (!dispatch_event(ev, p_node)) {
		return true; // the page took the press without starting a hold
	}
	hold = Hold();
	hold.node = _ref(p_node);
	hold.action = p_action;
	hold.mouse = p_mouse;
	hold.active = true;
	hold.duration = duration;
	dom.set_state(p_node, STATE_HOLDING, true);
	_set_hold_progress(p_node, 0.0f);
	return true;
}

void HtmlView::_hold_release(bool p_mouse, const StringName &p_action) {
	if (!hold.active) {
		return;
	}
	if (p_mouse ? hold.mouse : (!hold.mouse && hold.action == p_action)) {
		_hold_cancel(!hold.completed);
	}
}

void HtmlView::_hold_cancel(bool p_fire) {
	if (!hold.active) {
		return;
	}
	const Hold h = hold;
	hold = Hold();
	if (_alive(h.node)) {
		dom.set_state(h.node.id, STATE_HOLDING, false);
		_set_hold_progress(h.node.id, 0.0f);
		if (p_fire) {
			Ref<HtmlEvent> ev = _new_event("holdcancel", h.node.id, true, false);
			ev->action = String(h.action);
			ev->progress = h.duration > 0.0f ? CLAMP(h.elapsed / h.duration, 0.0f, 1.0f) : 0.0f;
			dispatch_event(ev, h.node.id);
		}
	}
}

void HtmlView::_hold_tick(double p_delta) {
	if (!hold.active || hold.completed) {
		return;
	}
	if (!_alive(hold.node)) {
		hold = Hold();
		return;
	}
	const NodeId node = hold.node.id;
	hold.elapsed += (float)p_delta;
	const float progress = CLAMP(hold.elapsed / hold.duration, 0.0f, 1.0f);
	_set_hold_progress(node, progress);
	if (_event_wanted(SNAME("holdprogress"))) { // every frame while held: nothing listens, nothing is built (task 721)
		Ref<HtmlEvent> ev = _new_event("holdprogress", node, true, false);
		ev->action = String(hold.action);
		ev->progress = progress;
		dispatch_event(ev, node);
	}
	if (!hold.active || !_alive(hold.node)) {
		return; // a handler cancelled it
	}
	if (progress >= 1.0f) {
		hold.completed = true;
		Ref<HtmlEvent> done = _new_event("holdcomplete", node, true, true);
		done->action = String(hold.action);
		done->progress = 1.0f;
		const bool allowed = dispatch_event(done, node);
		if (allowed && dom.is_alive(node)) {
			_ui_sound(ComputedStyle::SOUND_PRESS, node);
			_haptic_for(node);
			click_node(node);
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Haptics

void HtmlView::haptic(const String &p_preset, int p_device) {
	int index = -1;
	for (int i = 1; i < haptic_preset_count; i++) {
		if (p_preset == haptic_presets[i].name) {
			index = i;
			break;
		}
	}
	ERR_FAIL_COND_MSG(index < 0, vformat("'%s' is not a haptic preset (tick, light, medium, heavy, rumble).", p_preset));
	const int device = p_device >= 0 ? p_device : HtmlInputDevice::get_joypad();
	{
		HtmlConsole::Scope scope(get_instance_id(), nullptr, HtmlConsole::Scope::SIGNAL, &SNAME("haptic_requested"));
		emit_signal(SNAME("haptic_requested"), p_preset, device);
	}
	Input *input = Input::get_singleton();
	if (input && device >= 0 && input->get_connected_joypads().has(device)) {
		const HapticPreset &p = haptic_presets[index];
		input->start_joy_vibration(device, p.weak, p.strong, p.duration);
	}
}

void HtmlView::_haptic_for(NodeId p_node) {
	if (!haptics_enabled || HtmlInputDevice::get_device() != HtmlInputDevice::DEVICE_GAMEPAD) {
		return;
	}
	const ComputedStyle *st = _style_of(p_node);
	if (!st || st->haptic <= 0 || st->haptic >= haptic_preset_count) {
		return;
	}
	haptic(haptic_presets[st->haptic].name);
}

// ---------------------------------------------------------------------------------------------------------------------
// Input device and prompts

void HtmlView::set_preview_input_device(int p_device, int p_family) {
	if (preview_device == p_device && preview_family == p_family) {
		return;
	}
	preview_device = p_device;
	preview_family = p_family;
	device_serial_seen = UINT32_MAX;
	prompts_seen_version = UINT64_MAX;
	queue_update();
}

HtmlInputDevice::Device HtmlView::_prompt_device() const {
	return preview_device < 0 ? HtmlInputDevice::get_device() : HtmlInputDevice::Device(preview_device);
}

HtmlInputDevice::Family HtmlView::_prompt_family() const {
	return preview_device < 0 ? HtmlInputDevice::get_family() : HtmlInputDevice::Family(preview_family);
}

void HtmlView::_sync_device() {
	const NodeId root = _root_element();
	if (root == INVALID_NODE) {
		device_serial_seen = HtmlInputDevice::get_serial(); // no page to tell: _needs_frame() would ask again every frame
		return;
	}
	const uint32_t serial = HtmlInputDevice::get_serial();
	const uint32_t all = STATE_DEVICE_KEYBOARD | STATE_DEVICE_GAMEPAD | STATE_DEVICE_TOUCH | STATE_FAMILY_XBOX | STATE_FAMILY_PLAYSTATION | STATE_FAMILY_SWITCH;
	const HtmlInputDevice::Device device = _prompt_device();
	uint32_t want = device == HtmlInputDevice::DEVICE_GAMEPAD ? STATE_DEVICE_GAMEPAD : (device == HtmlInputDevice::DEVICE_TOUCH ? STATE_DEVICE_TOUCH : STATE_DEVICE_KEYBOARD);
	if (device == HtmlInputDevice::DEVICE_GAMEPAD) {
		// :-godot-device(xbox) and its kin only match while a pad of that family is the device in use; "generic" is a pad of no family.
		switch (_prompt_family()) {
			case HtmlInputDevice::FAMILY_XBOX:
				want |= STATE_FAMILY_XBOX;
				break;
			case HtmlInputDevice::FAMILY_PLAYSTATION:
				want |= STATE_FAMILY_PLAYSTATION;
				break;
			case HtmlInputDevice::FAMILY_SWITCH:
				want |= STATE_FAMILY_SWITCH;
				break;
			default:
				break;
		}
	}
	if (serial == device_serial_seen && (dom.get(root).state & all) == want) {
		return;
	}
	device_serial_seen = serial;
	if ((dom.get(root).state & all) != want) {
		dom.set_state(root, all, false);
		dom.set_state(root, want, true);
	}
	prompts_seen_version = UINT64_MAX; // glyphs follow the device
	if (preview_device < 0 && (emitted_device != (int)device || emitted_family != (int)HtmlInputDevice::get_family())) {
		const bool first = emitted_device < 0;
		emitted_device = (int)device;
		emitted_family = (int)HtmlInputDevice::get_family();
		if (!first && has_connections(SNAME("input_device_changed"))) {
			HtmlUI::warn_deprecated("HtmlView.input_device_changed", "the HtmlUI.input_device_changed signal");
			emit_signal(SNAME("input_device_changed"), HtmlInputDevice::device_name(device), HtmlInputDevice::family_name(HtmlInputDevice::get_family()));
		}
	}
}

String HtmlView::get_input_device() {
	return HtmlInputDevice::device_name(HtmlInputDevice::get_device());
}

String HtmlView::get_gamepad_family() {
	return HtmlInputDevice::family_name(HtmlInputDevice::get_family());
}

void HtmlView::set_input_device(const String &p_device, const String &p_family) {
	HtmlInputDevice::set_device(HtmlInputDevice::device_from_name(p_device), HtmlInputDevice::family_from_name(p_family));
}

void HtmlView::set_input_device_locked(bool p_locked) {
	HtmlInputDevice::set_locked(p_locked);
}

bool HtmlView::is_input_device_locked() {
	return HtmlInputDevice::is_locked();
}

uint32_t HtmlView::_prompt_environment() const {
	// What every prompt depends on besides its action: the glyph set in use (and its edits), icons or text, the language.
	Ref<HtmlInputGlyphs> glyphs = HtmlInputGlyphs::get_active();
	uint32_t h = hash_murmur3_one_32((uint32_t)(uint64_t)glyphs->get_instance_id(), 3);
	h = hash_murmur3_one_32(glyphs->get_revision(), h);
	h = hash_murmur3_one_32(HtmlInputGlyphs::icons_enabled() ? 1 : 0, h);
	TranslationServer *ts = TranslationServer::get_singleton();
	return hash_murmur3_one_32(ts ? ts->get_locale().hash() : 0, h);
}

bool HtmlView::_prompts_stale() const {
	if (!dom.has_seen_input_prompt() || prompt_states.is_empty()) {
		return false;
	}
	if (prompts_env_seen != _prompt_environment()) {
		return true;
	}
	for (const KeyValue<NodeId, PromptState> &kv : prompt_states) {
		if (HtmlInputGlyphs::bindings_signature(kv.value.action) != kv.value.signature) {
			return true; // the action was remapped
		}
	}
	return false;
}

// One glyph of a prompt (a key cap, a button, one modifier): an inline <svg> parsed from the glyph's markup, an <img> for a
// texture, else the label as text.
void HtmlView::_build_prompt_glyph(NodeId p_parent, const Dictionary &p_part) {
	const String kind = p_part["kind"];
	const String label = tr(String(p_part["label"]));
	if (kind == "svg") {
		Vector<NodeId> fresh;
		if (html_parse_fragment(String(p_part["svg"]), dom, p_parent, fresh) == OK) {
			bool placed = false;
			for (const NodeId c : fresh) {
				if (!placed && dom.get(c).type == NODE_ELEMENT) {
					dom.set_attribute(c, sn().class_attr, "-godot-glyph");
					dom.set_attribute(c, sn().aria_hidden, "true");
					dom.append_child(p_parent, c);
					placed = true;
				} else {
					notify_subtree_removed(c);
					dom.destroy_subtree(c);
				}
			}
			if (placed) {
				return;
			}
		}
	}
	Ref<Texture2D> tex = p_part.has("texture") ? Ref<Texture2D>(p_part["texture"]) : Ref<Texture2D>();
	if (kind == "texture" && tex.is_valid()) {
		const String url = vformat("godot-glyph://%s/%s/%d", String(p_part["family"]), String(p_part["token"]), (int64_t)tex->get_instance_id());
		html_ui_register_image(url, tex);
		const NodeId img = dom.create_element(sn().img);
		dom.set_attribute(img, sn().class_attr, "-godot-glyph");
		dom.set_attribute(img, sn().src, url);
		dom.set_attribute(img, sn().alt, label);
		dom.append_child(p_parent, img);
	} else if (!label.is_empty()) {
		const NodeId span = dom.create_element(sn().span);
		dom.set_attribute(span, sn().class_attr, "-godot-glyph");
		dom.append_child(span, dom.create_text(label));
		dom.append_child(p_parent, span);
	}
}

void HtmlView::_sync_prompts() {
	if (!dom.has_seen_input_prompt()) {
		return;
	}
	const uint32_t env_signature = _prompt_environment();
	const int layout = HtmlInputGlyphs::keyboard_layout();
	if (dom.get_version() == prompts_seen_version && env_signature == prompts_env_seen && !_prompts_stale()) {
		return;
	}
	Ref<HtmlInputGlyphs> glyphs = HtmlInputGlyphs::get_active();
	const String device = HtmlInputDevice::device_name(_prompt_device());
	const String family = HtmlInputDevice::family_name(_prompt_family());
	LocalVector<NodeId> prompts; // from the registry, not a walk of the page (the loop below changes it: a copy)
	for (NodeId n : dom.get_registry(Dom::REGISTRY_PROMPT)) {
		if (dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == sn().godot_input) {
			prompts.push_back(n);
		}
	}
	for (NodeId n : prompts) {
		const String *action_attr = dom.get_attribute(n, sn().action);
		const StringName action = action_attr ? action_attr->strip_edges() : String();
		// `device` and `family` pin a prompt to one device (a menu that always shows the pad's buttons); `bindings="all"` shows every binding.
		const String *forced = dom.get_attribute(n, sn().device);
		const String *forced_family = dom.get_attribute(n, sn().family);
		const String *which = dom.get_attribute(n, sn().bindings);
		// `player="2"` shows the glyphs of the pad that player holds (set_player_device()), as `device` and `family` would pin them.
		const String *player_attr = player_focus.is_empty() ? nullptr : dom.get_attribute(n, sn().player);
		const PlayerFocus *prompt_player = player_attr && player_attr->strip_edges().is_valid_int() ? player_focus.getptr((int)player_attr->strip_edges().to_int()) : nullptr;
		const bool pad_player = prompt_player && prompt_player->device >= 0;
		String dev = forced && !forced->strip_edges().is_empty() ? forced->strip_edges().to_lower() : device;
		String fam = forced_family && !forced_family->strip_edges().is_empty() ? forced_family->strip_edges().to_lower() : family;
		if (pad_player) {
			if (!forced || forced->strip_edges().is_empty()) {
				dev = "gamepad";
			}
			if (!forced_family || forced_family->strip_edges().is_empty()) {
				fam = HtmlInputDevice::family_name(HtmlInputDevice::family_for_joypad(prompt_player->device));
			}
		}
		const bool all = which && which->strip_edges().to_lower() == "all";
		// Any change to the page (a HUD counting down) brings every prompt here; one whose inputs are the same as when it was last
		// built is left as it is, rather than asked for its glyphs again (each of a key's lookups goes to the display server).
		PromptState &state = prompt_states[n];
		const uint32_t signature = HtmlInputGlyphs::bindings_signature(action);
		uint32_t inputs = hash_murmur3_one_32(env_signature, 7);
		inputs = hash_murmur3_one_32((uint32_t)layout, inputs);
		inputs = hash_murmur3_one_32(signature, inputs);
		inputs = hash_murmur3_one_32(all ? 1 : 0, inputs);
		inputs = hash_murmur3_one_32(dev.hash(), inputs);
		inputs = hash_murmur3_one_32(fam.hash(), inputs);
		inputs = hash_murmur3_one_32(String(action).hash(), inputs);
		if (state.described && state.inputs == inputs && (state.nothing_shown || dom.get(n).first_child != INVALID_NODE)) {
			continue;
		}
		const Array shown = glyphs->describe_bindings(action, dev, fam, all);
		String key = vformat("%d|%d|%s|%s|%d", (int64_t)env_signature, all ? 1 : 0, dev, fam, shown.size());
		for (const Variant &b : shown) {
			const Dictionary d = b;
			Ref<Texture2D> tex = d.has("texture") ? Ref<Texture2D>(d["texture"]) : Ref<Texture2D>();
			key += vformat("|%s/%s/%s/%s/%d/%d", String(d["kind"]), String(d["family"]), String(d["token"]), String(d["label"]), tex.is_valid() ? (int64_t)tex->get_instance_id() : 0, String(d.get("svg", String())).hash());
			for (const Variant &m : Array(d["modifiers"])) {
				key += "+" + String(Dictionary(m)["token"]);
			}
		}
		state.action = action;
		state.signature = signature;
		state.inputs = inputs;
		state.described = true;
		state.nothing_shown = shown.is_empty();
		if (state.key == key && dom.get(n).first_child != INVALID_NODE) {
			continue;
		}
		if (state.key == key && shown.is_empty()) {
			continue; // nothing to show, nothing changed
		}
		state.key = key;
		while (dom.get(n).first_child != INVALID_NODE) {
			const NodeId c = dom.get(n).first_child;
			notify_subtree_removed(c);
			dom.destroy_subtree(c);
		}
		String names; // what a screen reader says for the keys: "Ctrl+S or Enter"
		String visible_text;
		for (int i = 0; i < shown.size(); i++) {
			const Dictionary d = shown[i];
			if (i > 0) {
				const NodeId sep = dom.create_element(sn().span);
				dom.set_attribute(sep, sn().class_attr, "-godot-glyph-separator");
				dom.append_child(sep, dom.create_text("/"));
				dom.set_attribute(sep, sn().aria_hidden, "true");
				dom.append_child(n, sep);
				names += tr(" or ");
				visible_text += " / ";
			}
			const Array modifiers = d["modifiers"];
			String combo;
			for (const Variant &m : modifiers) {
				_build_prompt_glyph(n, m);
				const NodeId plus = dom.create_element(sn().span);
				dom.set_attribute(plus, sn().class_attr, "-godot-glyph-separator");
				dom.set_attribute(plus, sn().aria_hidden, "true");
				dom.append_child(plus, dom.create_text("+"));
				dom.append_child(n, plus);
				combo += tr(String(Dictionary(m)["label"])) + "+";
			}
			_build_prompt_glyph(n, d);
			combo += tr(String(d["label"]));
			names += combo;
			visible_text += combo;
		}
		if (!shown.is_empty()) {
			const Dictionary first = shown[0];
			dom.set_attribute(n, sn().glyph_kind, String(first["kind"]));
			dom.set_attribute(n, sn().glyph_family, String(first["family"]));
			dom.set_attribute(n, sn().glyph_token, String(first["token"]));
		} else {
			dom.set_attribute(n, sn().glyph_kind, "none");
			dom.set_attribute(n, sn().glyph_family, "");
			dom.set_attribute(n, sn().glyph_token, "");
		}
		dom.set_attribute(n, sn().glyph_label, visible_text);
		// The accessible name, "Press A to accept", unless the author wrote an aria-label or a role of their own.
		const String *current_label = dom.get_attribute(n, sn().aria_label);
		const bool author_label = current_label && *current_label != state.written_label;
		if (!author_label) {
			if (shown.is_empty()) {
				if (current_label) {
					dom.remove_attribute(n, sn().aria_label);
				}
				state.written_label = String();
			} else {
				Dictionary values;
				values["keys"] = names;
				values["action"] = tr(HtmlInputGlyphs::action_verb(action));
				state.written_label = tr("Press {keys} to {action}").format(values);
				dom.set_attribute(n, sn().aria_label, state.written_label);
			}
		}
		if (!dom.has_attribute(n, sn().role)) {
			dom.set_attribute(n, sn().role, "img");
		}
	}
	prompts_seen_version = dom.get_version();
	prompts_env_seen = env_signature;
}

// ---------------------------------------------------------------------------------------------------------------------
// Gamepad comforts

static uint64_t input_action_checks = 0;

uint64_t HtmlView::get_input_action_checks_for_test() {
	return input_action_checks;
}

void HtmlView::ensure_input_actions() {
	input_action_checks++;
	InputMap *map = InputMap::get_singleton();
	if (!map) {
		return;
	}
	struct Def {
		StringName name; // (made once: has_action() with a C string builds a name from the text every call)
		JoyAxis axis;
		float value;
	};
	static const Def defs[] = {
		{ StringName("html_ui_scroll_left"), JoyAxis::RIGHT_X, -1.0f },
		{ StringName("html_ui_scroll_right"), JoyAxis::RIGHT_X, 1.0f },
		{ StringName("html_ui_scroll_up"), JoyAxis::RIGHT_Y, -1.0f },
		{ StringName("html_ui_scroll_down"), JoyAxis::RIGHT_Y, 1.0f },
		{ StringName("html_ui_cursor_left"), JoyAxis::LEFT_X, -1.0f },
		{ StringName("html_ui_cursor_right"), JoyAxis::LEFT_X, 1.0f },
		{ StringName("html_ui_cursor_up"), JoyAxis::LEFT_Y, -1.0f },
		{ StringName("html_ui_cursor_down"), JoyAxis::LEFT_Y, 1.0f },
	};
	for (const Def &d : defs) {
		if (map->has_action(d.name)) {
			continue;
		}
		map->add_action(d.name, 0.2f);
		Ref<InputEventJoypadMotion> e;
		e.instantiate();
		e->set_axis(d.axis);
		e->set_axis_value(d.value);
		map->action_add_event(d.name, e);
	}
	// The context menu key of a keyboard (Menu, Shift+F10) and the gamepad's top face button: a `contextmenu` event on the focused element.
	if (!map->has_action("html_ui_context_menu")) {
		map->add_action("html_ui_context_menu", 0.5f);
		Ref<InputEventKey> menu_key;
		menu_key.instantiate();
		menu_key->set_keycode(Key::MENU);
		map->action_add_event("html_ui_context_menu", menu_key);
		Ref<InputEventKey> shift_f10;
		shift_f10.instantiate();
		shift_f10->set_keycode(Key::F10);
		shift_f10->set_shift_pressed(true);
		map->action_add_event("html_ui_context_menu", shift_f10);
		Ref<InputEventJoypadButton> pad;
		pad.instantiate();
		pad->set_button_index(JoyButton::Y);
		map->action_add_event("html_ui_context_menu", pad);
	}
	// The shoulder buttons page: a page of the scroll container the focus is in (the next snap position past one scrollport).
	struct ButtonDef {
		const char *name;
		JoyButton button;
	};
	static const ButtonDef buttons[] = {
		{ "html_ui_page_previous", JoyButton::LEFT_SHOULDER },
		{ "html_ui_page_next", JoyButton::RIGHT_SHOULDER },
	};
	for (const ButtonDef &d : buttons) {
		if (map->has_action(d.name)) {
			continue;
		}
		map->add_action(d.name, 0.5f);
		Ref<InputEventJoypadButton> e;
		e.instantiate();
		e->set_button_index(d.button);
		map->action_add_event(d.name, e);
	}
}

// The `contextmenu` event of the keyboard and the gamepad (Chrome fires it from the Menu key, on the focused element, at the middle of
// its box): the target is the focused element, else the top modal dialog, else the body; with the virtual cursor on and nothing focused
// it is the cursor's position. `pointer_type` says which device asked ("keyboard" or "gamepad").
void HtmlView::_fire_context_menu_from_input() {
	update_now();
	NodeId target = _alive(focused) ? focused.id : _top_modal();
	Vector2 position = get_size() * 0.5f;
	const bool gamepad = HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_GAMEPAD;
	if (target != INVALID_NODE) {
		position = _rect_of(target, true).get_center();
	} else if (virtual_cursor_enabled && cursor_pos_valid && gamepad) {
		position = cursor_pos;
		target = _node_at(cursor_pos);
	}
	if (target == INVALID_NODE) {
		target = dom.get_body();
	}
	if (target == INVALID_NODE) {
		target = _root_element();
	}
	if (target == INVALID_NODE) {
		return;
	}
	Ref<HtmlEvent> ev = _new_event("contextmenu", target, true, true);
	ev->position = position;
	ev->button = 2;
	ev->pointer_type = gamepad ? "gamepad" : "keyboard";
	if (dispatch_event(ev, target)) {
		forms.context_menu_show(*this, target, position, ev->pointer_type); // the default action: a text field's menu
	}
}

static bool actions_exist(const StringName *p_names, int p_count) {
	InputMap *map = InputMap::get_singleton();
	if (!map) {
		return false;
	}
	for (int i = 0; i < p_count; i++) {
		if (!map->has_action(p_names[i])) {
			return false;
		}
	}
	return true;
}

// The right stick scrolls the scroll container under the focus (else the document): the speed grows with the square of how far the
// stick is pushed, and the dead zone is the InputMap's own, for the html_ui_scroll_* actions.
void HtmlView::_tick_scroll_comfort(double p_delta) {
	static const StringName names[4] = { StringName("html_ui_scroll_left"), StringName("html_ui_scroll_right"), StringName("html_ui_scroll_up"), StringName("html_ui_scroll_down") };
	Input *input = Input::get_singleton();
	if (!input || !stick_scroll_enabled || view_inert || (!_alive(focused) && !has_focus() && modals.is_empty())) {
		return;
	}
	if (!actions_exist(names, 4)) { // (the actions are made when a view enters the tree: looked for again only when they are not there)
		ensure_input_actions();
		if (!actions_exist(names, 4)) {
			return;
		}
	}
	const Vector2 v = input->get_vector(names[0], names[1], names[2], names[3]);
	if (v == Vector2()) {
		return;
	}
	const float strength = MIN(1.0f, v.length());
	const Vector2 delta = v.normalized() * (strength * strength * stick_scroll_speed * (float)p_delta);
	NodeId start = _alive(focused) ? focused.id : _top_modal();
	if (start == INVALID_NODE) {
		start = _root_element();
	}
	BoxId box = start != INVALID_NODE ? _find_scroll_box(start, delta) : INVALID_BOX;
	if (box == INVALID_BOX && _root_element() != INVALID_NODE) {
		box = _find_scroll_box(_root_element(), delta);
	}
	if (box != INVALID_BOX) {
		scroller.cancel(*this, box); // the stick takes over from an animation
		_scroll_box_by(box, _user_scroll_delta(box, delta));
	}
}

void HtmlView::set_virtual_cursor_enabled(bool p_enabled) {
	if (virtual_cursor_enabled == p_enabled) {
		return;
	}
	virtual_cursor_enabled = p_enabled;
	if (p_enabled && !cursor_pos_valid) {
		cursor_pos = get_size() * 0.5f;
		cursor_pos_valid = true;
	}
	if (!p_enabled) {
		cursor_down = false;
	}
	queue_update();
}

void HtmlView::set_virtual_cursor_position(const Vector2 &p_position) {
	cursor_pos = p_position.clamp(Vector2(), get_size());
	cursor_pos_valid = true;
	queue_update();
}

// <godot-virtual-cursor>, the element `::-godot-virtual-cursor` styles: added to the document element while the cursor is on, shown
// while the gamepad is the device in use, moved with an inline transform.
void HtmlView::_sync_cursor_element() {
	const NodeId root = _root_element();
	if (root == INVALID_NODE) {
		return;
	}
	NodeId existing = INVALID_NODE;
	for (NodeId c = dom.get(root).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		if (dom.get(c).type == NODE_ELEMENT && dom.get(c).tag == sn().cursor_tag) {
			existing = c;
			break;
		}
	}
	if (!virtual_cursor_enabled) {
		if (existing != INVALID_NODE) {
			notify_subtree_removed(existing);
			dom.destroy_subtree(existing);
		}
		cursor_node = INVALID_NODE;
		return;
	}
	if (existing == INVALID_NODE) {
		existing = dom.create_element(sn().cursor_tag);
		dom.append_child(root, existing);
	}
	cursor_node = existing;
	// Above the dialogs and popovers too: the top layer, kept at the front.
	if (!dom.is_in_top_layer(existing) || dom.get_top_layer()[dom.get_top_layer().size() - 1] != existing) {
		dom.top_layer_add(existing);
	}
	const bool show = HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_GAMEPAD;
	if (show != !dom.has_attribute(existing, sn().hidden)) {
		if (show) {
			dom.remove_attribute(existing, sn().hidden);
		} else {
			dom.set_attribute(existing, sn().hidden, String());
		}
	}
}

// The left stick moves the cursor (the html_ui_cursor_* actions): slower over something that takes focus, and when the stick rests
// over one the cursor settles onto its centre.
void HtmlView::_tick_virtual_cursor(double p_delta) {
	static const StringName names[4] = { StringName("html_ui_cursor_left"), StringName("html_ui_cursor_right"), StringName("html_ui_cursor_up"), StringName("html_ui_cursor_down") };
	if (!virtual_cursor_enabled || view_inert) {
		return;
	}
	ensure_input_actions();
	if (!cursor_pos_valid) {
		cursor_pos = get_size() * 0.5f;
		cursor_pos_valid = true;
	}
	Input *input = Input::get_singleton();
	if (!input || !actions_exist(names, 4)) {
		return;
	}
	const Vector2 v = input->get_vector(names[0], names[1], names[2], names[3]);
	// A scrollbar thumb held with the cursor is dragged by it: the cursor neither slows nor settles onto the container.
	const NodeId under = scroller.bar_dragging() ? INVALID_NODE : _focusable_ancestor(_node_at(cursor_pos));
	Vector2 pos = cursor_pos;
	if (v != Vector2()) {
		cursor_idle = 0.0f;
		const float strength = MIN(1.0f, v.length());
		const float slow = under != INVALID_NODE ? 0.35f : 1.0f;
		pos += v.normalized() * (strength * strength * virtual_cursor_speed * slow * (float)p_delta);
		HtmlInputDevice::set_device(HtmlInputDevice::DEVICE_GAMEPAD, HtmlInputDevice::get_family());
	} else {
		cursor_idle += (float)p_delta;
		if (under != INVALID_NODE && cursor_idle > 0.12f) {
			const Rect2 r = _rect_of(under, true);
			pos = pos.lerp(r.get_center(), 1.0f - Math::exp(-18.0f * (float)p_delta));
		}
	}
	pos = pos.clamp(Vector2(), get_size());
	if (pos != cursor_pos) {
		cursor_pos = pos;
		Ref<InputEventMouseMotion> mm;
		mm.instantiate();
		mm->set_position(pos);
		mm->set_global_position(pos);
		_mouse_motion(mm);
	}
	if (cursor_node != INVALID_NODE && dom.is_alive(cursor_node) && cursor_style_pos != cursor_pos) {
		cursor_style_pos = cursor_pos;
		style_engine.set_inline_property(dom, cursor_node, SNAME("transform"), vformat("translate(%.1fpx, %.1fpx)", cursor_pos.x, cursor_pos.y));
		queue_update();
	}
}
