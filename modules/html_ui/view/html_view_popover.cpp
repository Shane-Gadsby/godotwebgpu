/**************************************************************************/
/*  html_view_popover.cpp                                                 */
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

// HtmlView, part five: popovers (HTML Standard, the Popover API): the popover attribute (auto, hint, manual), show, hide and toggle,
// popovertarget buttons, nested popovers, light dismiss, Escape, focus, and the beforetoggle and toggle events. A showing
// popover is in the top layer.

#include "html_view.h"

using namespace HtmlUI;

namespace {
struct PopoverNames {
	AttrName popover{ "popover" }, popovertarget{ "popovertarget" }, popovertargetaction{ "popovertargetaction" }, autofocus{ "autofocus" }, dialog{ "dialog" };
};
const PopoverNames &pn() {
	static PopoverNames n;
	return n;
}
} // namespace

HtmlView::PopoverType HtmlView::_popover_type(NodeId p_node) const {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT) {
		return POPOVER_NONE;
	}
	const String *value = dom.get_attribute(p_node, pn().popover);
	if (!value) {
		return POPOVER_NONE;
	}
	const String text = value->strip_edges().to_lower();
	if (text.is_empty() || text == "auto") {
		return POPOVER_AUTO;
	}
	if (text == "hint") {
		return POPOVER_HINT;
	}
	return POPOVER_MANUAL; // "manual", and what the attribute does with a value it does not know
}

String HtmlView::popover_get_type(NodeId p_popover) const {
	switch (_popover_type(p_popover)) {
		case POPOVER_AUTO:
			return "auto";
		case POPOVER_HINT:
			return "hint";
		case POPOVER_MANUAL:
			return "manual";
		default:
			return String();
	}
}

int HtmlView::_popover_index(NodeId p_node) const {
	for (int i = 0; i < popovers.size(); i++) {
		if (popovers[i].node.id == p_node && _alive(popovers[i].node)) {
			return i;
		}
	}
	return -1;
}

bool HtmlView::popover_is_open(NodeId p_popover) const {
	return _popover_index(p_popover) >= 0;
}

// The nearest inclusive ancestor of p_node that is a showing auto or hint popover, or is the invoker of one.
NodeId HtmlView::_nearest_open_popover(NodeId p_node) const {
	for (NodeId a = p_node; a != INVALID_NODE && dom.is_alive(a) && dom.get(a).type == NODE_ELEMENT; a = dom.get(a).parent) {
		const int own = _popover_index(a);
		if (own >= 0 && popovers[own].type != POPOVER_MANUAL) {
			return a;
		}
		for (int i = popovers.size() - 1; i >= 0; i--) {
			if (popovers[i].type != POPOVER_MANUAL && popovers[i].invoker.id == a && _alive(popovers[i].invoker) && _alive(popovers[i].node)) {
				return popovers[i].node.id;
			}
		}
	}
	return INVALID_NODE;
}

// The topmost showing popover the new one is nested in: through the DOM, or because it was invoked from inside that popover.
NodeId HtmlView::_topmost_popover_ancestor(NodeId p_node, NodeId p_invoker, bool p_hint) const {
	NodeId best = INVALID_NODE;
	int best_position = -1;
	auto check = [&](NodeId p_candidate) {
		if (p_candidate == INVALID_NODE) {
			return;
		}
		const NodeId target = _nearest_open_popover(p_candidate);
		const int position = target == INVALID_NODE ? -1 : _popover_index(target);
		if (position > best_position && (!p_hint || popovers[position].type == POPOVER_HINT || popovers[position].type == POPOVER_AUTO)) {
			best = target;
			best_position = position;
		}
	};
	check(p_invoker);
	check(dom.is_alive(p_node) ? dom.get(p_node).parent : INVALID_NODE);
	return best;
}

void HtmlView::_popover_finish_hide(int p_index, bool p_focus_previous, bool p_fire_events) {
	if (p_index < 0 || p_index >= popovers.size()) {
		return;
	}
	const PopoverEntry entry = popovers[p_index];
	if (!_alive(entry.node)) {
		popovers.remove_at(p_index);
		return;
	}
	const NodeId node = entry.node.id;
	if (p_fire_events) {
		Ref<HtmlEvent> ev = _new_event("beforetoggle", node, false, false);
		ev->old_state = "open";
		ev->new_state = "closed";
		if (_alive(entry.invoker)) {
			ev->related_target = entry.invoker.id;
			ev->related_target_generation = entry.invoker.generation;
		}
		dispatch_event(ev, node);
	}
	const int index = _popover_index(node); // the listener may have hidden it, or moved things
	if (index < 0) {
		return;
	}
	popovers.remove_at(index);
	if (dom.is_alive(node)) {
		dom.set_state(node, STATE_POPOVER_OPEN, false);
		dom.top_layer_remove(node);
		dom.set_implicit_anchor(node, INVALID_NODE);
	}
	const bool focus_inside = _alive(focused) && dom.is_alive(node) && dom.is_inclusive_ancestor(node, focused.id);
	if (focus_inside) {
		_set_focus(INVALID_NODE, false);
	}
	queue_update();
	update_now();
	_ui_sound(ComputedStyle::SOUND_CLOSE, node); // -godot-sound-close of the popover
	if (p_focus_previous && focus_inside && _alive(entry.previous_focus) && !_alive(focused) && _is_focusable(entry.previous_focus.id) && !_is_inert(entry.previous_focus.id)) {
		ui_sound.quiet_focus = true; // the close sound is the cue, not a focus move on top of it
		focus_node(entry.previous_focus.id, keyboard_modality || HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_GAMEPAD);
		ui_sound.quiet_focus = false;
	}
	PendingToggle t;
	t.node = entry.node;
	t.source = entry.invoker;
	t.opened = false;
	pending_toggles.push_back(t);
	queue_update(); // the toggle event goes out at the start of the next update, which nothing else may ask for (task 786)
}

// Hides every auto and hint popover above p_endpoint (all of them for no endpoint); manual popovers stay.
void HtmlView::_popover_hide_all_until(NodeId p_endpoint, bool p_focus_previous, bool p_hints_only) {
	const int end_index = p_endpoint == INVALID_NODE ? -1 : _popover_index(p_endpoint);
	int i = popovers.size() - 1;
	while (i > end_index && i >= 0) {
		if (i >= popovers.size()) {
			i = popovers.size() - 1;
			continue;
		}
		const PopoverType type = popovers[i].type;
		if (type != POPOVER_MANUAL && (!p_hints_only || type == POPOVER_HINT)) {
			_popover_finish_hide(i, p_focus_previous, true);
		}
		i--;
	}
}

bool HtmlView::popover_show(NodeId p_popover, NodeId p_invoker) {
	// A confined mod's markup opens nothing in the top layer, which is over the whole view (task 829). The game's own components
	// that it places keep their popups.
	if (p_invoker != INVALID_NODE && dom.is_alive(p_invoker) && dom.get(p_invoker).inert && dom.is_alive(p_popover) && dom.get(p_popover).inert) {
		report_problem(HtmlConsole::LEVEL_WARNING, String(), 0, 0, p_popover, "popover", "a mod without the FULL policy opens no popover over a page of the game's, so it stays closed.", "Show the menu inside the component, or offer the mod an API that opens one of yours.");
		return false;
	}
	ERR_FAIL_COND_V_MSG(p_popover == INVALID_NODE || !dom.is_alive(p_popover), false, "show_popover(): the element is gone.");
	PopoverType type = _popover_type(p_popover);
	ERR_FAIL_COND_V_MSG(type == POPOVER_NONE, false, "show_popover(): the element has no popover attribute.");
	if (_popover_index(p_popover) >= 0) {
		return false; // showing already
	}
	if (dialog_is_open(p_popover)) {
		return false; // an open dialog cannot be a popover at once
	}
	bool connected = false;
	for (NodeId a = p_popover; a != INVALID_NODE; a = dom.get(a).parent) {
		if (a == dom.get_document()) {
			connected = true;
			break;
		}
	}
	ERR_FAIL_COND_V_MSG(!connected, false, "show_popover(): the element is not in the document.");
	const NodeRef previous = _alive(focused) ? focused : NodeRef();
	{
		Ref<HtmlEvent> ev = _new_event("beforetoggle", p_popover, false, true);
		ev->old_state = "closed";
		ev->new_state = "open";
		if (p_invoker != INVALID_NODE && dom.is_alive(p_invoker)) {
			ev->related_target = p_invoker;
			ev->related_target_generation = dom.get(p_invoker).generation;
		}
		if (!dispatch_event(ev, p_popover)) {
			return false;
		}
	}
	type = _popover_type(p_popover);
	if (type == POPOVER_NONE || !dom.is_alive(p_popover) || _popover_index(p_popover) >= 0) {
		return false; // the listener changed its mind
	}
	if (type == POPOVER_AUTO) {
		const NodeId ancestor = _topmost_popover_ancestor(p_popover, p_invoker, false);
		_popover_hide_all_until(INVALID_NODE, false, true); // a hint does not stay open under an auto popover
		_popover_hide_all_until(ancestor, false);
	} else if (type == POPOVER_HINT) {
		NodeId ancestor = _topmost_popover_ancestor(p_popover, p_invoker, true);
		if (ancestor != INVALID_NODE && popovers[_popover_index(ancestor)].type != POPOVER_HINT) {
			ancestor = INVALID_NODE;
		}
		_popover_hide_all_until(ancestor, false, true);
	}
	if (!dom.is_alive(p_popover) || _popover_index(p_popover) >= 0) {
		return false;
	}
	PopoverEntry entry;
	entry.node = _ref(p_popover);
	entry.type = type;
	entry.previous_focus = previous;
	if (p_invoker != INVALID_NODE && dom.is_alive(p_invoker)) {
		entry.invoker = _ref(p_invoker);
	}
	popovers.push_back(entry);
	dom.set_state(p_popover, STATE_POPOVER_OPEN, true);
	dom.top_layer_add(p_popover);
	if (entry.invoker.id != INVALID_NODE) {
		dom.set_implicit_anchor(p_popover, entry.invoker.id);
	}
	Widgets::popover_opening(*this, p_popover); // a submenu is marked before it is placed
	queue_update();
	update_now();
	_ui_sound(ComputedStyle::SOUND_OPEN, p_popover);
	ui_sound.quiet_focus = true;
	_popover_focus_into(p_popover);
	Widgets::popover_shown(*this, p_popover); // a menu focuses its first item
	ui_sound.quiet_focus = false;
	PendingToggle t;
	t.node = entry.node;
	t.source = entry.invoker;
	t.opened = true;
	pending_toggles.push_back(t);
	queue_update(); // the toggle event goes out at the start of the next update, which nothing else may ask for (task 786)
	return true;
}

bool HtmlView::popover_hide(NodeId p_popover) {
	const int index = _popover_index(p_popover);
	if (index < 0) {
		return false;
	}
	if (popovers[index].type != POPOVER_MANUAL) {
		_popover_hide_all_until(p_popover, true); // what opened above it goes first
	}
	_popover_finish_hide(_popover_index(p_popover), true, true);
	return true;
}

bool HtmlView::popover_toggle(NodeId p_popover, int p_force, NodeId p_invoker) {
	const bool open = popover_is_open(p_popover);
	if (open && p_force != 1) {
		popover_hide(p_popover);
	} else if (!open && p_force != 0) {
		popover_show(p_popover, p_invoker);
	}
	return popover_is_open(p_popover);
}

// The popover focusing steps: the popover (or what is inside it) that asks for autofocus. Nothing else takes focus.
void HtmlView::_popover_focus_into(NodeId p_popover) {
	NodeId target = INVALID_NODE;
	if (dom.has_attribute(p_popover, pn().autofocus) && _is_focusable(p_popover)) {
		target = p_popover;
	}
	for (NodeId n = dom.next_in_tree_order(p_popover, p_popover); target == INVALID_NODE && n != INVALID_NODE; n = dom.next_in_tree_order(n, p_popover)) {
		if (dom.get(n).type == NODE_ELEMENT && dom.has_attribute(n, pn().autofocus) && _is_focusable(n)) {
			target = n;
		}
	}
	if (target != INVALID_NODE) {
		focus_node(target, keyboard_modality || HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_GAMEPAD);
	}
}

// A button (or input of type button, submit, reset, image) with popovertarget shows, hides or toggles its popover.
bool HtmlView::_popover_invoker_activate(NodeId p_invoker) {
	const String *target_id = dom.get_attribute(p_invoker, pn().popovertarget);
	if (!target_id) {
		return false;
	}
	if (dom.get(p_invoker).tag == SNAME("input")) {
		const String *type = dom.get_attribute(p_invoker, SNAME("type"));
		const String t = type ? type->to_lower() : String("text");
		if (t != "button" && t != "submit" && t != "reset" && t != "image") {
			return false;
		}
	}
	const NodeId target = dom.get_referenced_element(p_invoker, StringName(target_id->strip_edges()));
	if (target == INVALID_NODE || _popover_type(target) == POPOVER_NONE || dom.reaches_out(p_invoker, target)) {
		return false;
	}
	String action = "toggle";
	if (const String *a = dom.get_attribute(p_invoker, pn().popovertargetaction)) {
		action = a->strip_edges().to_lower();
	}
	const bool open = popover_is_open(target);
	if (action == "show") {
		if (!open) {
			popover_show(target, p_invoker);
		}
	} else if (action == "hide") {
		if (open) {
			popover_hide(target);
		}
	} else {
		popover_toggle(target, -1, p_invoker);
	}
	return true;
}

// What Escape closes: the topmost modal dialog or auto and hint popover in the top layer.
NodeId HtmlView::_popover_cancel_target() const {
	const LocalVector<NodeId> &layer = dom.get_top_layer();
	for (int i = (int)layer.size() - 1; i >= 0; i--) {
		const NodeId n = layer[i];
		if (!dom.is_alive(n)) {
			continue;
		}
		if (dom.get(n).state & STATE_MODAL) {
			return n;
		}
		const int index = _popover_index(n);
		if (index >= 0 && popovers[index].type != POPOVER_MANUAL) {
			return n;
		}
	}
	return INVALID_NODE;
}

// Light dismiss (HTML Standard, "light dismiss open popovers"): a press and a release that both land outside every popover close
// them all; one inside a popover closes what opened above it. Nothing when the press went down in one and came up elsewhere.
void HtmlView::_popover_pointer_down(NodeId p_target) {
	popover_down_valid = true;
	const NodeId a = _nearest_open_popover(p_target);
	popover_down_target = a != INVALID_NODE ? _ref(a) : NodeRef();
}

void HtmlView::_popover_pointer_up(NodeId p_target) {
	if (!popover_down_valid) {
		return;
	}
	popover_down_valid = false;
	const NodeId down = _alive(popover_down_target) ? popover_down_target.id : INVALID_NODE;
	popover_down_target = NodeRef();
	bool any = false;
	for (const PopoverEntry &e : popovers) {
		any = any || e.type != POPOVER_MANUAL;
	}
	if (!any) {
		return;
	}
	const NodeId a = _nearest_open_popover(p_target);
	if (a == down) {
		_popover_hide_all_until(a, false);
	}
}

// Drops the popovers that left the document or lost their attribute, and fires the `toggle` events of the ones that changed.
void HtmlView::_sync_popovers() {
	for (int i = popovers.size() - 1; i >= 0; i--) {
		const PopoverEntry &e = popovers[i];
		if (_alive(e.node) && dom.is_in_top_layer(e.node.id) && _popover_type(e.node.id) != POPOVER_NONE) {
			continue;
		}
		if (_alive(e.node)) {
			dom.set_state(e.node.id, STATE_POPOVER_OPEN, false);
			dom.top_layer_remove(e.node.id);
			dom.set_implicit_anchor(e.node.id, INVALID_NODE);
			_sound_close_behind_back(e.node);
		}
		popovers.remove_at(i);
	}
	if (pending_toggles.is_empty()) {
		return;
	}
	const Vector<PendingToggle> list = pending_toggles;
	pending_toggles.clear();
	for (const PendingToggle &t : list) {
		if (!_alive(t.node)) {
			continue;
		}
		Ref<HtmlEvent> ev = _new_event("toggle", t.node.id, false, false);
		ev->old_state = t.opened ? "closed" : "open";
		ev->new_state = t.opened ? "open" : "closed";
		if (_alive(t.source)) {
			ev->related_target = t.source.id;
			ev->related_target_generation = t.source.generation;
		}
		dispatch_event(ev, t.node.id);
	}
}
