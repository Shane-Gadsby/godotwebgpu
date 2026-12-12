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

#include "../paint/display_list_builder.h"
#include "html_view.h"

#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/input/input_map.h"
#include "scene/main/node.h"

using namespace HtmlUI;

namespace {
struct ScopeNames {
	StringName inert{ "inert" }, open{ "open" }, dialog{ "dialog" }, autofocus{ "autofocus" }, hold_duration{ "hold-duration" }, hold_action{ "hold-action" };
	StringName action{ "action" }, device{ "device" }, godot_input{ "godot-input" }, cursor_tag{ "godot-virtual-cursor" }, hidden{ "hidden" };
	StringName class_attr{ "class" }, src{ "src" }, alt{ "alt" }, span{ "span" }, img{ "img" };
	StringName glyph_kind{ "data-glyph-kind" }, glyph_family{ "data-glyph-family" }, glyph_token{ "data-glyph-token" };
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
	for (int i = modals.size() - 1; i >= 0; i--) {
		const NodeRef &d = modals[i].dialog;
		if (!_alive(d) || !dom.has_attribute(d.id, sn().open)) {
			if (_alive(d)) {
				dom.set_state(d.id, STATE_MODAL, false);
				dom.top_layer_remove(d.id);
			}
			modals.remove_at(i);
		}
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
	HashMap<NodeId, String>::ConstIterator it = dialog_return_values.find(p_dialog);
	return it ? it->value : String();
}

void HtmlView::dialog_set_return_value(NodeId p_dialog, const String &p_value) {
	dialog_return_values[p_dialog] = p_value;
}

void HtmlView::dialog_show(NodeId p_dialog, bool p_modal) {
	ERR_FAIL_COND_MSG(p_dialog == INVALID_NODE || !dom.is_alive(p_dialog) || dom.get(p_dialog).tag != sn().dialog, "show() and show_modal() are for <dialog> elements.");
	if (dialog_is_open(p_dialog)) {
		if (p_modal && !dialog_is_modal(p_dialog)) {
			WARN_PRINT("HtmlView: show_modal() on a dialog that is already open as a non-modal one does nothing.");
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
		dialog_return_values[p_dialog] = *p_return_value;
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
			group_memory[n] = _ref(p_node);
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
		HashMap<NodeId, NodeRef>::ConstIterator it = group_memory.find(g);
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
	const Rect2 cur = rotate_for_direction(p_direction, _focus_rect(f));
	// The best candidate in the direction of travel: the smallest distance along it, plus a penalty for sideways offset, minus a
	// bonus for overlapping the current element's extent. p_inside limits the search to a subtree, p_outside leaves one out.
	auto pick = [&](NodeId p_inside, NodeId p_outside) {
		NodeId best = INVALID_NODE;
		float best_score = 0.0f;
		for (NodeId n : candidates) {
			if (n == f || dom.is_inclusive_ancestor(n, f) || dom.is_inclusive_ancestor(f, n)) {
				continue;
			}
			if (p_inside != INVALID_NODE && !dom.is_inclusive_ancestor(p_inside, n)) {
				continue;
			}
			if (p_outside != INVALID_NODE && dom.is_inclusive_ancestor(p_outside, n)) {
				continue;
			}
			const Rect2 c = rotate_for_direction(p_direction, _focus_rect(n));
			if (c.size.x <= 0.0f || c.size.y <= 0.0f) {
				continue;
			}
			const float cur_end = cur.position.x + cur.size.x;
			const float c_end = c.position.x + c.size.x;
			if (!(c.position.x + c.size.x * 0.5f > cur.position.x + cur.size.x * 0.5f + 0.5f) || c_end <= cur_end - 0.5f) {
				continue;
			}
			const float along = MAX(0.0f, c.position.x - cur_end);
			const float gap = MAX(0.0f, MAX(c.position.y - (cur.position.y + cur.size.y), cur.position.y - (c.position.y + c.size.y)));
			const float overlap = MAX(0.0f, MIN(c.position.y + c.size.y, cur.position.y + cur.size.y) - MAX(c.position.y, cur.position.y));
			const float center_dy = Math::abs((c.position.y + c.size.y * 0.5f) - (cur.position.y + cur.size.y * 0.5f));
			const float score = along + gap * 3.0f + center_dy * 0.5f - overlap * 0.25f;
			if (best == INVALID_NODE || score < best_score) {
				best = n;
				best_score = score;
			}
		}
		return best;
	};

	NodeId best = INVALID_NODE;
	const NodeId group = _group_of(f);
	bool group_trapped = false;
	if (group != INVALID_NODE) {
		best = pick(group, INVALID_NODE);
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
	note_input_event(p_event);
}

bool HtmlView::dispatch_action(const StringName &p_action, bool p_pressed, bool p_echo, float p_strength, const Ref<InputEvent> &p_event) {
	actions_down[p_action] = p_pressed;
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

bool HtmlView::route_action(const StringName &p_action, bool p_pressed, float p_strength, bool p_echo) {
	actions_down[p_action] = p_pressed;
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
	const bool relevant = p_event->is_class("InputEventKey") || p_event->is_class("InputEventJoypadButton") || p_event->is_class("InputEventJoypadMotion") || p_event->is_class("InputEventMouseButton") || p_event->is_class("InputEventScreenTouch") || p_event->is_class("InputEventAction");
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
	if (String(p_action) == "html_ui_context_menu") {
		_fire_context_menu_from_input();
		return true;
	}
	// An element that asks to be held for this action.
	if (!hold.active) {
		const NodeId scope = _top_modal();
		const NodeId start = scope != INVALID_NODE ? scope : dom.get_document();
		for (NodeId n = dom.next_in_tree_order(start, start); n != INVALID_NODE; n = dom.next_in_tree_order(n, start)) {
			if (dom.get(n).type != NODE_ELEMENT) {
				continue;
			}
			const String *wanted = dom.get_attribute(n, sn().hold_action);
			if (!wanted || StringName(wanted->strip_edges()) != p_action) {
				continue;
			}
			if (_is_inert(n) || !layout_tree.node_to_box.has(n)) {
				continue;
			}
			if (_hold_start(n, p_action, false)) {
				return true;
			}
		}
	}
	if (String(p_action) == "ui_cancel" && _popover_cancel_target() != INVALID_NODE) {
		cancel_handled_event = p_event.ptr();
		request_cancel();
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Hold to confirm

float HtmlView::_hold_duration_of(NodeId p_node) const {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT) {
		return 0.0f;
	}
	const ComputedStyle *st = _style_of(p_node);
	if (st && st->hold_duration > 0.0f) {
		return st->hold_duration;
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
	style_engine.set_inline_property(dom, p_node, StringName("--hold-progress"), String::num(p_progress, 3));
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
	Ref<HtmlEvent> ev = _new_event("holdprogress", node, true, false);
	ev->action = String(hold.action);
	ev->progress = progress;
	dispatch_event(ev, node);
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
	emit_signal(SNAME("haptic_requested"), p_preset, device);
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

void HtmlView::_sync_device() {
	const NodeId root = _root_element();
	if (root == INVALID_NODE) {
		return;
	}
	const uint32_t serial = HtmlInputDevice::get_serial();
	const uint32_t all = STATE_DEVICE_KEYBOARD | STATE_DEVICE_GAMEPAD | STATE_DEVICE_TOUCH;
	const uint32_t want = HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_GAMEPAD ? STATE_DEVICE_GAMEPAD : (HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_TOUCH ? STATE_DEVICE_TOUCH : STATE_DEVICE_KEYBOARD);
	if (serial == device_serial_seen && (dom.get(root).state & all) == want) {
		return;
	}
	device_serial_seen = serial;
	if ((dom.get(root).state & all) != want) {
		dom.set_state(root, all, false);
		dom.set_state(root, want, true);
	}
	prompts_seen_version = UINT64_MAX; // glyphs follow the device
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

void HtmlView::_sync_prompts() {
	if (!dom.has_seen_input_prompt()) {
		return;
	}
	if (dom.get_version() == prompts_seen_version) {
		return;
	}
	Ref<HtmlInputGlyphs> glyphs = HtmlInputGlyphs::get_active();
	const String device = HtmlInputDevice::device_name(HtmlInputDevice::get_device());
	const String family = HtmlInputDevice::family_name(HtmlInputDevice::get_family());
	LocalVector<NodeId> prompts;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == sn().godot_input) {
			prompts.push_back(n);
		}
	}
	for (NodeId n : prompts) {
		const String *action = dom.get_attribute(n, sn().action);
		const String *forced = dom.get_attribute(n, sn().device);
		const String dev = forced && !forced->strip_edges().is_empty() ? forced->strip_edges().to_lower() : device;
		const Dictionary d = glyphs->describe_action(action ? action->strip_edges() : String(), dev, family);
		Ref<Texture2D> tex = d.has("texture") ? Ref<Texture2D>(d["texture"]) : Ref<Texture2D>();
		const String kind = d["kind"];
		const String key = vformat("%s|%s|%s|%s|%d", kind, String(d["family"]), String(d["token"]), String(d["label"]), tex.is_valid() ? (int64_t)tex->get_instance_id() : 0);
		HashMap<NodeId, String>::Iterator it = prompt_keys.find(n);
		if (it && it->value == key && dom.get(n).first_child != INVALID_NODE) {
			continue;
		}
		prompt_keys[n] = key;
		while (dom.get(n).first_child != INVALID_NODE) {
			const NodeId c = dom.get(n).first_child;
			notify_subtree_removed(c);
			dom.destroy_subtree(c);
		}
		dom.set_attribute(n, sn().glyph_kind, kind);
		dom.set_attribute(n, sn().glyph_family, String(d["family"]));
		dom.set_attribute(n, sn().glyph_token, String(d["token"]));
		const String label = d["label"];
		if (kind == "texture" && tex.is_valid()) {
			const String url = vformat("godot-glyph://%s/%s/%d", String(d["family"]), String(d["token"]), (int64_t)tex->get_instance_id());
			html_ui_register_image(url, tex);
			const NodeId img = dom.create_element(sn().img);
			dom.set_attribute(img, sn().class_attr, "-godot-glyph");
			dom.set_attribute(img, sn().src, url);
			dom.set_attribute(img, sn().alt, label);
			dom.append_child(n, img);
		} else if (kind == "text") {
			const NodeId span = dom.create_element(sn().span);
			dom.set_attribute(span, sn().class_attr, "-godot-glyph");
			dom.append_child(span, dom.create_text(label));
			dom.append_child(n, span);
		}
	}
	prompts_seen_version = dom.get_version();
}

// ---------------------------------------------------------------------------------------------------------------------
// Gamepad comforts

void HtmlView::ensure_input_actions() {
	InputMap *map = InputMap::get_singleton();
	if (!map) {
		return;
	}
	struct Def {
		const char *name;
		JoyAxis axis;
		float value;
	};
	static const Def defs[] = {
		{ "html_ui_scroll_left", JoyAxis::RIGHT_X, -1.0f },
		{ "html_ui_scroll_right", JoyAxis::RIGHT_X, 1.0f },
		{ "html_ui_scroll_up", JoyAxis::RIGHT_Y, -1.0f },
		{ "html_ui_scroll_down", JoyAxis::RIGHT_Y, 1.0f },
		{ "html_ui_cursor_left", JoyAxis::LEFT_X, -1.0f },
		{ "html_ui_cursor_right", JoyAxis::LEFT_X, 1.0f },
		{ "html_ui_cursor_up", JoyAxis::LEFT_Y, -1.0f },
		{ "html_ui_cursor_down", JoyAxis::LEFT_Y, 1.0f },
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
	dispatch_event(ev, target);
}

static bool actions_exist(const char *const *p_names, int p_count) {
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
	static const char *const names[4] = { "html_ui_scroll_left", "html_ui_scroll_right", "html_ui_scroll_up", "html_ui_scroll_down" };
	Input *input = Input::get_singleton();
	if (!input || !stick_scroll_enabled || view_inert || (!_alive(focused) && !has_focus() && modals.is_empty())) {
		return;
	}
	ensure_input_actions();
	if (!actions_exist(names, 4)) {
		return;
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
		const NodeId owner = box == 0 ? INVALID_NODE : layout_tree.boxes[box].node;
		for (uint32_t i = 0; i < smooth_scrolls.size(); i++) {
			if (smooth_scrolls[i].node == owner) {
				smooth_scrolls.remove_at(i);
				break;
			}
		}
		_scroll_box_by(box, delta);
	}
}

void HtmlView::_tick_smooth_scroll(double p_delta) {
	if (smooth_scrolls.is_empty()) {
		return;
	}
	const float k = 1.0f - Math::exp(-14.0f * (float)p_delta);
	for (int i = (int)smooth_scrolls.size() - 1; i >= 0; i--) {
		const SmoothScroll &s = smooth_scrolls[i];
		BoxId box = 0;
		if (s.node != INVALID_NODE) {
			HashMap<NodeId, BoxId>::ConstIterator it = layout_tree.node_to_box.find(s.node);
			if (!it) {
				smooth_scrolls.remove_at(i);
				continue;
			}
			box = it->value;
		}
		if (box >= layout_tree.boxes.size()) {
			smooth_scrolls.remove_at(i);
			continue;
		}
		const Vector2 cur = box == 0 ? document_scroll : layout_tree.boxes[box].scroll_offset;
		const Vector2 diff = s.target - cur;
		if (diff.length() < 0.5f) {
			_scroll_box_by(box, diff);
			smooth_scrolls.remove_at(i);
		} else if (!_scroll_box_by(box, diff * k)) {
			smooth_scrolls.remove_at(i);
		}
	}
	queue_update();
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
	static const char *const names[4] = { "html_ui_cursor_left", "html_ui_cursor_right", "html_ui_cursor_up", "html_ui_cursor_down" };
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
	const NodeId under = _focusable_ancestor(_node_at(cursor_pos));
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
		style_engine.set_inline_property(dom, cursor_node, StringName("transform"), vformat("translate(%.1fpx, %.1fpx)", cursor_pos.x, cursor_pos.y));
		queue_update();
	}
}
