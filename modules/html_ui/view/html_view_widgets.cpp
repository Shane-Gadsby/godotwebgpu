/**************************************************************************/
/*  html_view_widgets.cpp                                                 */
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

// HtmlView, the compound widgets: tabs, splitters and menus as built-in behaviour (task 634). See view/html_view_widgets.h.

#include "html_view_widgets.h"

#include "html_view.h"

#include "core/input/input.h"
#include "core/io/config_file.h"
#include "core/os/time.h"

using namespace HtmlUI;

namespace HtmlUI {
// A splitter as the layout has it now: the two panes, the axis, and the sizes in px along it.
struct SplitInfo {
	NodeId sep = INVALID_NODE;
	NodeId container = INVALID_NODE;
	NodeId primary = INVALID_NODE;
	bool main_x = false; // the panes sit side by side
	bool primary_after = false; // the primary pane is after the separator in the tree
	bool flip = false; // the main axis runs against the tree order (row-reverse, a right-to-left row)
	float container_size = 0.0f; // the container's content box
	float primary_size = 0.0f; // the primary pane's border box
	float extra = 0.0f; // the primary pane's border and padding when its size is the content box's
	float vmin = 0.0f;
	float vmax = 100.0f;
};
} // namespace HtmlUI

// ---------------------------------------------------------------------------------------------------------------------
// Roles and small helpers

String Widgets::role_of(HtmlView &p_view, NodeId p_node) {
	if (p_node == INVALID_NODE || !p_view.dom.is_alive(p_node) || p_view.dom.get(p_node).type != NODE_ELEMENT) {
		return String();
	}
	const String *r = p_view.dom.get_attribute(p_node, SNAME("role"));
	if (!r) {
		return String();
	}
	String t = r->strip_edges().to_lower();
	const int space = t.find_char(' ');
	return space > 0 ? t.substr(0, space) : t;
}

bool Widgets::is_menuitem_role(const String &p_role) {
	return p_role == "menuitem" || p_role == "menuitemcheckbox" || p_role == "menuitemradio";
}

NodeId Widgets::ancestor_role(HtmlView &p_view, NodeId p_node, const char *p_role, bool p_inclusive) {
	Dom &dom = p_view.dom;
	if (p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return INVALID_NODE;
	}
	for (NodeId a = p_inclusive ? p_node : dom.get(p_node).parent; a != INVALID_NODE && dom.is_alive(a) && dom.get(a).type == NODE_ELEMENT; a = dom.get(a).parent) {
		if (dom.has_attribute(a, SNAME("role")) && role_of(p_view, a) == p_role) {
			return a;
		}
	}
	return INVALID_NODE;
}

bool Widgets::is_displayed(HtmlView &p_view, NodeId p_node) {
	return p_node != INVALID_NODE && p_view.dom.is_alive(p_node) && p_view.layout_tree.node_to_box.has(p_node);
}

bool Widgets::is_disabled(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	if (dom.has_attribute(p_node, SNAME("disabled"))) {
		return true;
	}
	const String *a = dom.get_attribute(p_node, SNAME("aria-disabled"));
	return a && a->strip_edges().to_lower() == "true";
}

NodeId Widgets::prev_element(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	for (NodeId s = dom.get(p_node).prev_sibling; s != INVALID_NODE; s = dom.get(s).prev_sibling) {
		if (dom.get(s).type == NODE_ELEMENT && !dom.get(s).internal) {
			return s;
		}
	}
	return INVALID_NODE;
}

void Widgets::set_attr(HtmlView &p_view, NodeId p_node, const char *p_name, const String &p_value) {
	const StringName name(p_name);
	const String *cur = p_view.dom.get_attribute(p_node, name);
	if (!cur || *cur != p_value) {
		p_view.dom.set_attribute(p_node, name, p_value);
	}
}

bool Widgets::rtl(HtmlView &p_view, NodeId p_node) {
	const ComputedStyle *st = p_view._style_of(p_node);
	return st && st->direction == DIRECTION_RTL;
}

NodeId Widgets::first_token_id(HtmlView &p_view, NodeId p_node, const char *p_attribute) {
	const String *v = p_view.dom.get_attribute(p_node, StringName(p_attribute));
	if (!v) {
		return INVALID_NODE;
	}
	const String t = v->strip_edges();
	if (t.is_empty()) {
		return INVALID_NODE;
	}
	const int space = t.find_char(' ');
	const NodeId id = p_view.dom.get_element_by_id(StringName(space > 0 ? t.substr(0, space) : t));
	return id != INVALID_NODE && p_view.dom.is_alive(id) ? id : INVALID_NODE;
}

// The nearest inclusive ancestor of p_node that is a showing popover itself (not one it invokes).
NodeId Widgets::containing_popover(HtmlView &p_view, NodeId p_node) {
	for (NodeId a = p_node; a != INVALID_NODE && p_view.dom.is_alive(a) && p_view.dom.get(a).type == NODE_ELEMENT; a = p_view.dom.get(a).parent) {
		if (p_view._popover_index(a) >= 0) {
			return a;
		}
	}
	return INVALID_NODE;
}

// ---------------------------------------------------------------------------------------------------------------------
// Tabs

void Widgets::tabs_of(HtmlView &p_view, NodeId p_tablist, LocalVector<NodeId> &r_tabs) {
	Dom &dom = p_view.dom;
	for (NodeId n = dom.next_in_tree_order(p_tablist, p_tablist); n != INVALID_NODE; n = dom.next_in_tree_order(n, p_tablist)) {
		if (dom.get(n).type != NODE_ELEMENT || dom.get(n).internal || !dom.has_attribute(n, SNAME("role"))) {
			continue;
		}
		if (role_of(p_view, n) == "tab" && ancestor_role(p_view, n, "tablist") == p_tablist) {
			r_tabs.push_back(n);
		}
	}
}

int Widgets::selected_index(HtmlView &p_view, const LocalVector<NodeId> &p_tabs) {
	for (uint32_t i = 0; i < p_tabs.size(); i++) {
		const String *s = p_view.dom.get_attribute(p_tabs[i], SNAME("aria-selected"));
		if (s && s->strip_edges().to_lower() == "true") {
			return (int)i;
		}
	}
	return -1;
}

// The panel of each tab: the element aria-controls names; else the tabpanel whose aria-labelledby names the tab; else, when the page has
// as many tabpanels after the tab list (its siblings) as there are tabs, the one at the same position.
void Widgets::panels_for(HtmlView &p_view, NodeId p_tablist, const LocalVector<NodeId> &p_tabs, LocalVector<NodeId> &r_panels) {
	Dom &dom = p_view.dom;
	r_panels.clear();
	bool unresolved = false;
	for (NodeId tab : p_tabs) {
		NodeId p = INVALID_NODE;
		if (const String *c = dom.get_attribute(tab, SNAME("aria-controls"))) {
			const String t = c->strip_edges();
			const int space = t.find_char(' ');
			const NodeId id = dom.get_referenced_element(tab, StringName(space > 0 ? t.substr(0, space) : t));
			p = id != INVALID_NODE && dom.is_alive(id) ? id : INVALID_NODE;
		}
		unresolved = unresolved || p == INVALID_NODE;
		r_panels.push_back(p);
	}
	if (!unresolved) {
		return;
	}
	const NodeId top = dom.get(p_tablist).parent;
	if (top != INVALID_NODE && dom.is_alive(top)) {
		for (NodeId n = dom.next_in_tree_order(top, top); n != INVALID_NODE; n = dom.next_in_tree_order(n, top)) {
			if (dom.get(n).type != NODE_ELEMENT || !dom.has_attribute(n, SNAME("aria-labelledby"))) {
				continue;
			}
			const String *r = dom.get_attribute(n, SNAME("role"));
			if (!r || r->strip_edges().to_lower() != "tabpanel") {
				continue;
			}
			const String lb = dom.get_attribute(n, SNAME("aria-labelledby"))->strip_edges();
			const int space = lb.find_char(' ');
			const NodeId tab = dom.get_referenced_element(n, StringName(space > 0 ? lb.substr(0, space) : lb));
			for (uint32_t i = 0; i < p_tabs.size(); i++) {
				if (p_tabs[i] == tab && r_panels[i] == INVALID_NODE) {
					r_panels[i] = n;
				}
			}
		}
	}
	bool still = false;
	for (NodeId p : r_panels) {
		still = still || p == INVALID_NODE;
	}
	if (!still) {
		return;
	}
	LocalVector<NodeId> siblings;
	for (NodeId s = dom.public_next_sibling(p_tablist); s != INVALID_NODE; s = dom.public_next_sibling(s)) {
		if (dom.get(s).type == NODE_ELEMENT) {
			const String *r = dom.get_attribute(s, SNAME("role"));
			if (r && r->strip_edges().to_lower() == "tabpanel") {
				siblings.push_back(s);
			}
		}
	}
	if (siblings.size() == p_tabs.size()) {
		for (uint32_t i = 0; i < p_tabs.size(); i++) {
			if (r_panels[i] == INVALID_NODE) {
				r_panels[i] = siblings[i];
			}
		}
	}
}

// Puts aria-selected, the roving tabindex and the panels' `hidden` in step with the selected tab.
void Widgets::apply_tabs(HtmlView &p_view, NodeId p_tablist, int p_selected) {
	Dom &dom = p_view.dom;
	LocalVector<NodeId> tabs, panels;
	tabs_of(p_view, p_tablist, tabs);
	panels_for(p_view, p_tablist, tabs, panels);
	for (uint32_t i = 0; i < tabs.size(); i++) {
		const bool on = (int)i == p_selected;
		set_attr(p_view, tabs[i], "aria-selected", on ? "true" : "false");
		set_attr(p_view, tabs[i], "tabindex", on ? "0" : "-1");
		const NodeId panel = panels[i];
		if (panel == INVALID_NODE || !dom.is_alive(panel)) {
			continue;
		}
		const bool hidden = dom.has_attribute(panel, SNAME("hidden"));
		if (on && hidden) {
			dom.remove_attribute(panel, SNAME("hidden"));
		} else if (!on && !hidden) {
			dom.set_attribute(panel, SNAME("hidden"), String());
		}
	}
	p_view.queue_update();
}

void Widgets::sync_tablist(HtmlView &p_view, NodeId p_tablist) {
	LocalVector<NodeId> tabs;
	tabs_of(p_view, p_tablist, tabs);
	if (tabs.is_empty()) {
		return;
	}
	int sel = selected_index(p_view, tabs);
	for (uint32_t i = 0; sel < 0 && i < tabs.size(); i++) {
		if (!is_disabled(p_view, tabs[i])) {
			sel = (int)i;
		}
	}
	apply_tabs(p_view, p_tablist, sel);
}

// Selects the tab at p_index: `change` on the tab list first (cancelable; related_target the tab, old_value and new_value the indices), then
// the attributes and the panels. With p_focus_tab the tab takes the focus; a focus that was in the panel that goes away moves to the tab.
bool Widgets::select_tab(HtmlView &p_view, NodeId p_tablist, int p_index, bool p_focus_tab, bool p_visible) {
	Dom &dom = p_view.dom;
	LocalVector<NodeId> tabs;
	tabs_of(p_view, p_tablist, tabs);
	if (p_index < 0 || p_index >= (int)tabs.size() || is_disabled(p_view, tabs[p_index])) {
		return false;
	}
	const int current = selected_index(p_view, tabs);
	const NodeId tab = tabs[p_index];
	NodeId old_panel = INVALID_NODE;
	if (current != p_index) {
		LocalVector<NodeId> panels;
		panels_for(p_view, p_tablist, tabs, panels);
		old_panel = current >= 0 ? panels[current] : INVALID_NODE;
		Ref<HtmlEvent> ev = p_view._new_event("change", p_tablist, false, true);
		ev->related_target = tab;
		ev->related_target_generation = dom.get(tab).generation;
		ev->old_value = current;
		ev->new_value = p_index;
		ev->detail = p_index;
		if (!p_view.dispatch_event(ev, p_tablist)) {
			return false; // the page said no
		}
		if (!dom.is_alive(p_tablist) || !dom.is_alive(tab)) {
			return false;
		}
	}
	apply_tabs(p_view, p_tablist, p_index);
	const bool focus_was_in_old = old_panel != INVALID_NODE && dom.is_alive(old_panel) && p_view._alive(p_view.focused) && dom.is_inclusive_ancestor(old_panel, p_view.focused.id);
	if (p_focus_tab || focus_was_in_old) {
		p_view.focus_node(tab, p_visible);
	}
	return true;
}

// The tab list a shoulder button or Ctrl+PageUp/PageDown belongs to: the one the focus is in or the panel it is in belongs to; else the first
// one shown in the nearest ancestor that has one.
NodeId Widgets::tablist_for(HtmlView &p_view, NodeId p_focus) {
	Dom &dom = p_view.dom;
	NodeId start = p_focus;
	if (start == INVALID_NODE || !dom.is_alive(start)) {
		start = p_view._top_modal();
		if (start == INVALID_NODE) {
			start = dom.get_body();
		}
		if (start == INVALID_NODE) {
			return INVALID_NODE;
		}
	}
	for (NodeId n = start; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		if (!dom.has_attribute(n, SNAME("role"))) {
			continue;
		}
		const String r = role_of(p_view, n);
		if (r == "tablist") {
			return n;
		}
		if (r == "tabpanel") {
			// The tab that names it, or the tab list of the tabs that control it, or the tab list just before it.
			const NodeId tab = first_token_id(p_view, n, "aria-labelledby");
			if (tab != INVALID_NODE) {
				const NodeId tl = ancestor_role(p_view, tab, "tablist");
				if (tl != INVALID_NODE) {
					return tl;
				}
			}
			const NodeId top = dom.get(n).parent;
			for (NodeId t = top != INVALID_NODE ? dom.next_in_tree_order(top, top) : INVALID_NODE; t != INVALID_NODE; t = dom.next_in_tree_order(t, top)) {
				if (dom.get(t).type == NODE_ELEMENT && dom.has_attribute(t, SNAME("role")) && role_of(p_view, t) == "tab") {
					const NodeId panel = first_token_id(p_view, t, "aria-controls");
					const NodeId tl = ancestor_role(p_view, t, "tablist");
					if (panel == n && tl != INVALID_NODE) {
						return tl;
					}
				}
			}
			for (NodeId s = prev_element(p_view, n); s != INVALID_NODE; s = prev_element(p_view, s)) {
				if (role_of(p_view, s) == "tablist") {
					return s;
				}
			}
		}
	}
	for (NodeId a = start; a != INVALID_NODE && dom.is_alive(a) && dom.get(a).type == NODE_ELEMENT; a = dom.get(a).parent) {
		for (NodeId n = dom.next_in_tree_order(a, a); n != INVALID_NODE; n = dom.next_in_tree_order(n, a)) {
			if (dom.get(n).type == NODE_ELEMENT && !dom.get(n).internal && dom.has_attribute(n, SNAME("role")) && role_of(p_view, n) == "tablist" && is_displayed(p_view, n)) {
				return n;
			}
		}
	}
	return INVALID_NODE;
}

// Moves the selection p_step tabs on (round the ends), over the disabled ones. True when there is a tab list to move in.
bool Widgets::step_tabs(HtmlView &p_view, NodeId p_tablist, int p_step, bool p_focus_tab, bool p_visible) {
	LocalVector<NodeId> tabs;
	tabs_of(p_view, p_tablist, tabs);
	const int count = (int)tabs.size();
	if (count == 0) {
		return false;
	}
	const int current = selected_index(p_view, tabs);
	const int from = current >= 0 ? current : (p_step > 0 ? -1 : 0);
	for (int k = 1; k <= count; k++) {
		const int idx = ((from + p_step * k) % count + count) % count;
		if (!is_disabled(p_view, tabs[idx])) {
			select_tab(p_view, p_tablist, idx, p_focus_tab, p_visible);
			return true;
		}
	}
	return true;
}

// The keys of a focused tab: the arrows along the list (Left and Right, Up and Down for aria-orientation=vertical) move the focus to the
// neighbour and, unless the list says data-activation="manual", select it; Home and End go to the ends.
bool Widgets::tab_key(HtmlView &p_view, NodeId p_tab, Key p_key) {
	Dom &dom = p_view.dom;
	const NodeId tl = ancestor_role(p_view, p_tab, "tablist");
	if (tl == INVALID_NODE) {
		return false;
	}
	const String *o = dom.get_attribute(tl, SNAME("aria-orientation"));
	const bool vertical = o && o->strip_edges().to_lower() == "vertical";
	Key prev_key = vertical ? Key::UP : Key::LEFT;
	Key next_key = vertical ? Key::DOWN : Key::RIGHT;
	if (!vertical && rtl(p_view, tl)) {
		SWAP(prev_key, next_key);
	}
	int step = 0;
	bool edge = false;
	bool last = false;
	if (p_key == next_key) {
		step = 1;
	} else if (p_key == prev_key) {
		step = -1;
	} else if (p_key == Key::HOME || p_key == Key::END) {
		edge = true;
		last = p_key == Key::END;
	} else {
		return false;
	}
	LocalVector<NodeId> tabs;
	tabs_of(p_view, tl, tabs);
	const int count = (int)tabs.size();
	int at = -1;
	for (int i = 0; i < count; i++) {
		if (tabs[i] == p_tab) {
			at = i;
		}
	}
	if (at < 0) {
		return false;
	}
	int target = -1;
	if (edge) {
		for (int k = 0; k < count && target < 0; k++) {
			const int idx = last ? count - 1 - k : k;
			if (!is_disabled(p_view, tabs[idx])) {
				target = idx;
			}
		}
	} else {
		for (int k = 1; k <= count && target < 0; k++) {
			const int idx = ((at + step * k) % count + count) % count;
			if (!is_disabled(p_view, tabs[idx])) {
				target = idx;
			}
		}
	}
	if (target < 0) {
		return true;
	}
	const String *a = dom.get_attribute(tl, SNAME("data-activation"));
	if (a && a->strip_edges().to_lower() == "manual") {
		p_view.focus_node(tabs[target], true);
	} else {
		select_tab(p_view, tl, target, true, true);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Menus

// The nearest menu or menu bar above a menu item.
NodeId Widgets::menu_of(HtmlView &p_view, NodeId p_item) {
	Dom &dom = p_view.dom;
	for (NodeId a = dom.get(p_item).parent; a != INVALID_NODE && dom.is_alive(a) && dom.get(a).type == NODE_ELEMENT; a = dom.get(a).parent) {
		if (!dom.has_attribute(a, SNAME("role"))) {
			continue;
		}
		const String r = role_of(p_view, a);
		if (r == "menu" || r == "menubar") {
			return a;
		}
	}
	return INVALID_NODE;
}

// The items the keys move over: the menu's own, shown and not disabled, in tree order.
void Widgets::menu_items(HtmlView &p_view, NodeId p_menu, LocalVector<NodeId> &r_items) {
	Dom &dom = p_view.dom;
	for (NodeId n = dom.next_in_tree_order(p_menu, p_menu); n != INVALID_NODE; n = dom.next_in_tree_order(n, p_menu)) {
		if (dom.get(n).type != NODE_ELEMENT || dom.get(n).internal || !dom.has_attribute(n, SNAME("role"))) {
			continue;
		}
		if (is_menuitem_role(role_of(p_view, n)) && menu_of(p_view, n) == p_menu && is_displayed(p_view, n) && !is_disabled(p_view, n)) {
			r_items.push_back(n);
		}
	}
}

// The menu an item opens: the popover its popovertarget names, when that is a role=menu.
NodeId Widgets::submenu_of(HtmlView &p_view, NodeId p_item) {
	const NodeId t = first_token_id(p_view, p_item, "popovertarget");
	if (t == INVALID_NODE || p_view._popover_type(t) == HtmlView::POPOVER_NONE) {
		return INVALID_NODE;
	}
	return role_of(p_view, t) == "menu" ? t : INVALID_NODE;
}

NodeId Widgets::menu_popover(HtmlView &p_view, NodeId p_menu) {
	return containing_popover(p_view, p_menu);
}

void Widgets::focus_menu_item(HtmlView &p_view, NodeId p_menu, bool p_last) {
	LocalVector<NodeId> items;
	menu_items(p_view, p_menu, items);
	if (items.is_empty()) {
		return;
	}
	p_view.focus_node(p_last ? items[items.size() - 1] : items[0], p_view.keyboard_modality || HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_GAMEPAD);
}

bool Widgets::open_submenu(HtmlView &p_view, NodeId p_item, bool p_last) {
	const NodeId sub = submenu_of(p_view, p_item);
	if (sub == INVALID_NODE) {
		return false;
	}
	if (!p_view.popover_is_open(sub)) {
		p_view.popover_show(sub, p_item);
	}
	if (p_view.popover_is_open(sub)) {
		p_view.keyboard_modality = true;
		focus_menu_item(p_view, sub, p_last);
	}
	return true;
}

// Closes the menu the item is in and every menu it was opened from (the outermost menu popover of the chain), the focus going back to what opened it.
void Widgets::close_menus(HtmlView &p_view, NodeId p_from) {
	NodeId outer = INVALID_NODE;
	NodeId p = containing_popover(p_view, p_from);
	for (int guard = 0; p != INVALID_NODE && guard < 32; guard++) {
		if (role_of(p_view, p) != "menu") {
			break;
		}
		outer = p;
		const int idx = p_view._popover_index(p);
		const NodeId inv = idx >= 0 && p_view._alive(p_view.popovers[idx].invoker) ? p_view.popovers[idx].invoker.id : INVALID_NODE;
		const NodeId up = inv != INVALID_NODE ? containing_popover(p_view, inv) : INVALID_NODE;
		if (up == INVALID_NODE || up == p) {
			break;
		}
		p = up;
	}
	if (outer != INVALID_NODE) {
		p_view.popover_hide(outer);
	}
}

void Widgets::popover_opening(HtmlView &p_view, NodeId p_popover) {
	if (!p_view.dom.has_attribute(p_popover, SNAME("role")) || role_of(p_view, p_popover) != "menu") {
		return;
	}
	// A menu opened from an item of another menu is a submenu: it goes beside that item (style/ua_stylesheet.css).
	const int idx = p_view._popover_index(p_popover);
	bool submenu = false;
	if (idx >= 0 && p_view._alive(p_view.popovers[idx].invoker)) {
		const NodeId m = menu_of(p_view, p_view.popovers[idx].invoker.id);
		submenu = m != INVALID_NODE && role_of(p_view, m) == "menu";
	}
	if (submenu) {
		set_attr(p_view, p_popover, "data-godot-submenu", String());
	} else if (p_view.dom.has_attribute(p_popover, SNAME("data-godot-submenu"))) {
		p_view.dom.remove_attribute(p_popover, SNAME("data-godot-submenu"));
	}
}

void Widgets::popover_shown(HtmlView &p_view, NodeId p_popover) {
	if (!p_view.dom.has_attribute(p_popover, SNAME("role")) || role_of(p_view, p_popover) != "menu") {
		return;
	}
	if (p_view._alive(p_view.focused) && p_view.dom.is_inclusive_ancestor(p_popover, p_view.focused.id)) {
		return; // an item that asked for autofocus has it
	}
	focus_menu_item(p_view, p_popover, false);
}

bool Widgets::move_in_menu(HtmlView &p_view, NodeId p_item, NodeId p_menu, int p_step, bool p_to_edge, bool p_last) {
	LocalVector<NodeId> items;
	menu_items(p_view, p_menu, items);
	const int n = (int)items.size();
	if (n == 0) {
		return true;
	}
	int at = -1;
	for (int i = 0; i < n; i++) {
		if (items[i] == p_item) {
			at = i;
		}
	}
	int target = 0;
	if (p_to_edge) {
		target = p_last ? n - 1 : 0;
	} else if (at < 0) {
		target = p_step > 0 ? 0 : n - 1;
	} else {
		target = ((at + p_step) % n + n) % n;
	}
	p_view.focus_node(items[target], true);
	return true;
}

// Left and Right in a menu bar: the neighbouring item takes the focus, and its menu opens when one was open (or p_open_menu).
bool Widgets::menubar_neighbour(HtmlView &p_view, NodeId p_bar_item, int p_step, bool p_open_menu) {
	const NodeId bar = menu_of(p_view, p_bar_item);
	if (bar == INVALID_NODE) {
		return false;
	}
	LocalVector<NodeId> items;
	menu_items(p_view, bar, items);
	const int n = (int)items.size();
	if (n == 0) {
		return true;
	}
	int at = -1;
	for (int i = 0; i < n; i++) {
		if (items[i] == p_bar_item) {
			at = i;
		}
	}
	const int target = at < 0 ? 0 : ((at + p_step) % n + n) % n;
	if (items[target] == p_bar_item) {
		return true;
	}
	const NodeId current_sub = submenu_of(p_view, p_bar_item);
	const bool was_open = current_sub != INVALID_NODE && p_view.popover_is_open(current_sub);
	if (was_open) {
		p_view.popover_hide(current_sub);
	}
	p_view.focus_node(items[target], true);
	if ((p_open_menu || was_open) && submenu_of(p_view, items[target]) != INVALID_NODE) {
		open_submenu(p_view, items[target], false);
	}
	return true;
}

// Type-ahead: the item whose label starts with what was typed in the last second (the same letter again goes to the next one).
bool Widgets::type_ahead(HtmlView &p_view, NodeId p_item, NodeId p_menu, char32_t p_char) {
	const uint64_t now = Time::get_singleton()->get_ticks_usec();
	if (now - typeahead_usec > 1000000) {
		typeahead = String();
	}
	typeahead_usec = now;
	typeahead += String::chr(p_char);
	String needle = typeahead.to_lower();
	bool repeated = true;
	for (int i = 1; i < needle.length(); i++) {
		repeated = repeated && needle[i] == needle[0];
	}
	if (repeated) {
		needle = needle.substr(0, 1);
	}
	LocalVector<NodeId> items;
	menu_items(p_view, p_menu, items);
	const int n = (int)items.size();
	int at = -1;
	for (int i = 0; i < n; i++) {
		if (items[i] == p_item) {
			at = i;
		}
	}
	const int first = (repeated && typeahead.length() > 1) || typeahead.length() == 1 ? at + 1 : MAX(at, 0);
	for (int k = 0; k < n; k++) {
		const NodeId c = items[((first + k) % n + n) % n];
		const String *label = p_view.dom.get_attribute(c, SNAME("aria-label"));
		const String text = (label ? *label : p_view.dom.get_text_content(c)).strip_edges().to_lower();
		if (text.begins_with(needle)) {
			p_view.focus_node(c, true);
			return true;
		}
	}
	return true;
}

bool Widgets::typed_in_menu(HtmlView &p_view, NodeId p_item, const Ref<InputEventKey> &p_event) {
	if (p_event.is_null()) {
		return false;
	}
	const char32_t c = p_event->get_unicode();
	if (c < 32 || c == ' ' || p_event->is_ctrl_pressed() || p_event->is_alt_pressed() || p_event->is_meta_pressed()) {
		return false;
	}
	const NodeId menu = menu_of(p_view, p_item);
	if (menu == INVALID_NODE) {
		return false;
	}
	return p_view.rare.make().widgets.type_ahead(p_view, p_item, menu, c);
}

// The keys of a focused menu item (WAI-ARIA Authoring Practices "menu bar" and "menu button").
bool Widgets::menu_key(HtmlView &p_view, NodeId p_item, const Ref<InputEventKey> &p_event, Key p_key) {
	const NodeId menu = menu_of(p_view, p_item);
	if (menu == INVALID_NODE) {
		return false;
	}
	const bool bar = role_of(p_view, menu) == "menubar";
	const NodeId sub = submenu_of(p_view, p_item);
	const bool is_rtl = rtl(p_view, menu);
	const Key onward = is_rtl ? Key::LEFT : Key::RIGHT; // the side the text runs to
	const Key backward = is_rtl ? Key::RIGHT : Key::LEFT;
	if (bar) {
		if (p_key == onward) {
			return menubar_neighbour(p_view, p_item, 1, false);
		}
		if (p_key == backward) {
			return menubar_neighbour(p_view, p_item, -1, false);
		}
		if (p_key == Key::DOWN) {
			return sub != INVALID_NODE && open_submenu(p_view, p_item, false);
		}
		if (p_key == Key::UP) {
			return sub != INVALID_NODE && open_submenu(p_view, p_item, true);
		}
		if (p_key == Key::HOME || p_key == Key::END) {
			return move_in_menu(p_view, p_item, menu, 0, true, p_key == Key::END);
		}
		return typed_in_menu(p_view, p_item, p_event);
	}
	if (p_key == Key::DOWN) {
		return move_in_menu(p_view, p_item, menu, 1, false, false);
	}
	if (p_key == Key::UP) {
		return move_in_menu(p_view, p_item, menu, -1, false, false);
	}
	if (p_key == Key::HOME || p_key == Key::END) {
		return move_in_menu(p_view, p_item, menu, 0, true, p_key == Key::END);
	}
	const NodeId pop = containing_popover(p_view, menu);
	NodeId inv = INVALID_NODE;
	if (pop != INVALID_NODE) {
		const int idx = p_view._popover_index(pop);
		if (idx >= 0 && p_view._alive(p_view.popovers[idx].invoker)) {
			inv = p_view.popovers[idx].invoker.id;
		}
	}
	const NodeId inv_menu = inv != INVALID_NODE ? menu_of(p_view, inv) : INVALID_NODE;
	const bool from_bar = inv_menu != INVALID_NODE && role_of(p_view, inv_menu) == "menubar";
	if (p_key == onward) {
		if (sub != INVALID_NODE) {
			return open_submenu(p_view, p_item, false);
		}
		if (from_bar) {
			return menubar_neighbour(p_view, inv, 1, true); // on to the next menu of the bar
		}
		return pop != INVALID_NODE;
	}
	if (p_key == backward) {
		if (inv_menu != INVALID_NODE && !from_bar) {
			p_view.popover_hide(pop); // a submenu closes, the focus back on the item that opened it
			return true;
		}
		if (from_bar) {
			return menubar_neighbour(p_view, inv, -1, true);
		}
		return pop != INVALID_NODE;
	}
	return typed_in_menu(p_view, p_item, p_event);
}

// A click on a menu item: a submenu's item opens it, a check or radio item changes, any other chooses; choosing closes the menus.
bool Widgets::activate_menuitem(HtmlView &p_view, NodeId p_item, const String &p_role) {
	Dom &dom = p_view.dom;
	if (is_disabled(p_view, p_item)) {
		return true;
	}
	if (dom.has_attribute(p_item, SNAME("popovertarget"))) {
		p_view._popover_invoker_activate(p_item);
		return true;
	}
	if (p_role == "menuitemcheckbox" || p_role == "menuitemradio") {
		const String *c = dom.get_attribute(p_item, SNAME("aria-checked"));
		const bool checked = c && c->strip_edges().to_lower() == "true";
		if (p_role == "menuitemcheckbox") {
			set_attr(p_view, p_item, "aria-checked", checked ? "false" : "true");
		} else if (!checked) {
			// A radio group is the radio items between two separators of the same menu.
			const NodeId menu = menu_of(p_view, p_item);
			int group = 0;
			int item_group = -1;
			LocalVector<Pair<NodeId, int>> radios;
			for (NodeId n = menu != INVALID_NODE ? dom.next_in_tree_order(menu, menu) : INVALID_NODE; n != INVALID_NODE; n = dom.next_in_tree_order(n, menu)) {
				if (dom.get(n).type != NODE_ELEMENT || dom.get(n).internal) {
					continue;
				}
				const String r = dom.has_attribute(n, SNAME("role")) ? role_of(p_view, n) : String();
				if (r == "separator" || dom.get(n).tag == SNAME("hr")) {
					group++;
				} else if (r == "menuitemradio" && menu_of(p_view, n) == menu) {
					radios.push_back(Pair<NodeId, int>(n, group));
					if (n == p_item) {
						item_group = group;
					}
				}
			}
			for (const Pair<NodeId, int> &rd : radios) {
				if (rd.second == item_group) {
					set_attr(p_view, rd.first, "aria-checked", rd.first == p_item ? "true" : "false");
				}
			}
			if (radios.is_empty()) {
				set_attr(p_view, p_item, "aria-checked", "true");
			}
		} else {
			close_menus(p_view, p_item);
			return true; // a radio that is on stays on: no change
		}
		Ref<HtmlEvent> ev = p_view._new_event("change", p_item, false, false);
		ev->new_value = p_role == "menuitemcheckbox" ? !checked : true;
		ev->old_value = p_role == "menuitemcheckbox" ? checked : false;
		p_view.dispatch_event(ev, p_item);
	}
	close_menus(p_view, p_item);
	return true;
}

void Widgets::tab_pressed(HtmlView &p_view) {
	if (p_view.popovers.is_empty() || !p_view._alive(p_view.focused)) {
		return;
	}
	const NodeId pop = containing_popover(p_view, p_view.focused.id);
	if (pop != INVALID_NODE && role_of(p_view, pop) == "menu") {
		close_menus(p_view, pop);
	}
}

void Widgets::hover(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	NodeId item = INVALID_NODE;
	NodeId a = p_node;
	for (int depth = 0; depth < 6 && a != INVALID_NODE && dom.is_alive(a) && dom.get(a).type == NODE_ELEMENT; depth++, a = dom.get(a).parent) {
		if (dom.has_attribute(a, SNAME("role")) && is_menuitem_role(role_of(p_view, a))) {
			item = a;
			break;
		}
	}
	if (item == INVALID_NODE || is_disabled(p_view, item)) {
		return;
	}
	const NodeId menu = menu_of(p_view, item);
	if (menu == INVALID_NODE) {
		return;
	}
	const NodeId sub = submenu_of(p_view, item);
	if (role_of(p_view, menu) == "menubar") {
		// With a menu of the bar open, the pointer over another item opens that one's menu instead.
		LocalVector<NodeId> items;
		menu_items(p_view, menu, items);
		NodeId open_sub = INVALID_NODE;
		for (NodeId i : items) {
			const NodeId s = submenu_of(p_view, i);
			if (s != INVALID_NODE && p_view.popover_is_open(s)) {
				open_sub = s;
			}
		}
		if (open_sub == INVALID_NODE || (sub != INVALID_NODE && p_view.popover_is_open(sub)) || sub == open_sub) {
			return;
		}
		p_view.popover_hide(open_sub);
		if (sub != INVALID_NODE) {
			p_view.popover_show(sub, item);
			p_view.focus_node(item, false);
		}
		return;
	}
	if (!p_view._alive(p_view.focused) || p_view.focused.id != item) {
		p_view.focus_node(item, false);
	}
	const NodeId pop = containing_popover(p_view, menu);
	if (sub != INVALID_NODE) {
		if (!p_view.popover_is_open(sub)) {
			if (pop != INVALID_NODE) {
				p_view._popover_hide_all_until(pop, false);
			}
			p_view.popover_show(sub, item);
			p_view.focus_node(item, false); // the pointer is on the item: the focus stays there
		}
	} else if (pop != INVALID_NODE) {
		p_view._popover_hide_all_until(pop, false); // a submenu that was open above this menu closes
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Splitters

bool Widgets::is_splitter(HtmlView &p_view, NodeId p_node) {
	return p_node != INVALID_NODE && p_view.dom.is_alive(p_node) && p_view.dom.get(p_node).type == NODE_ELEMENT && p_view.dom.has_attribute(p_node, SNAME("tabindex")) && p_view.dom.has_attribute(p_node, SNAME("role")) && role_of(p_view, p_node) == "separator";
}

bool Widgets::split_info(HtmlView &p_view, NodeId p_sep, SplitInfo &r_info) {
	Dom &dom = p_view.dom;
	if (!is_splitter(p_view, p_sep)) {
		return false;
	}
	r_info = SplitInfo();
	r_info.sep = p_sep;
	r_info.container = dom.get(p_sep).parent;
	if (r_info.container == INVALID_NODE || !dom.is_alive(r_info.container) || dom.get(r_info.container).type != NODE_ELEMENT) {
		return false;
	}
	NodeId primary = first_token_id(p_view, p_sep, "aria-controls");
	if (primary == INVALID_NODE) {
		primary = prev_element(p_view, p_sep);
	}
	if (primary == INVALID_NODE || primary == p_sep || dom.get(primary).parent != r_info.container) {
		return false;
	}
	r_info.primary = primary;
	for (NodeId s = dom.get(p_sep).next_sibling; s != INVALID_NODE; s = dom.get(s).next_sibling) {
		if (s == primary) {
			r_info.primary_after = true;
		}
	}
	const ComputedStyle *cst = p_view._style_of(r_info.container);
	const String *o = dom.get_attribute(p_sep, SNAME("aria-orientation"));
	const String orientation = o ? o->strip_edges().to_lower() : String();
	if (orientation == "vertical") {
		r_info.main_x = true;
	} else if (orientation == "horizontal") {
		r_info.main_x = false;
	} else {
		r_info.main_x = cst && (cst->flex_direction == FLEX_ROW || cst->flex_direction == FLEX_ROW_REVERSE);
	}
	const bool reversed = cst && (r_info.main_x ? cst->flex_direction == FLEX_ROW_REVERSE : cst->flex_direction == FLEX_COLUMN_REVERSE);
	r_info.flip = reversed != (r_info.main_x && cst && cst->direction == DIRECTION_RTL);
	NodeBoxMap::ConstIterator cb = p_view.layout_tree.node_to_box.find(r_info.container);
	NodeBoxMap::ConstIterator pb = p_view.layout_tree.node_to_box.find(primary);
	if (!cb || !pb || cb->value >= p_view.layout_tree.boxes.size() || pb->value >= p_view.layout_tree.boxes.size()) {
		return false;
	}
	const Box &cbox = p_view.layout_tree.boxes[cb->value];
	const Box &pbox = p_view.layout_tree.boxes[pb->value];
	if (r_info.main_x) {
		r_info.container_size = cbox.border_rect.size.x - cbox.border.left - cbox.border.right - cbox.padding.left - cbox.padding.right;
		r_info.primary_size = pbox.border_rect.size.x;
	} else {
		r_info.container_size = cbox.border_rect.size.y - cbox.border.top - cbox.border.bottom - cbox.padding.top - cbox.padding.bottom;
		r_info.primary_size = pbox.border_rect.size.y;
	}
	const ComputedStyle *pst = p_view._style_of(primary);
	if (pst && pst->box_sizing != BOX_SIZING_BORDER_BOX) {
		r_info.extra = r_info.main_x ? pbox.border.left + pbox.border.right + pbox.padding.left + pbox.padding.right : pbox.border.top + pbox.border.bottom + pbox.padding.top + pbox.padding.bottom;
	}
	if (const String *mn = dom.get_attribute(p_sep, SNAME("aria-valuemin"))) {
		r_info.vmin = CLAMP((float)mn->strip_edges().to_float(), 0.0f, 100.0f);
	}
	if (const String *mx = dom.get_attribute(p_sep, SNAME("aria-valuemax"))) {
		r_info.vmax = CLAMP((float)mx->strip_edges().to_float(), r_info.vmin, 100.0f);
	}
	return r_info.container_size > 0.0f;
}

float Widgets::split_value(HtmlView &p_view, NodeId p_sep, const SplitInfo &p_info) {
	return p_info.container_size > 0.0f ? p_info.primary_size / p_info.container_size * 100.0f : 0.0f;
}

// 45, 52.5: a number as the page would write it (aria-valuenow), two decimals at most.
static String number_text(double p_value) {
	const double v = Math::snapped(p_value, 0.01);
	return Math::is_equal_approx(v, Math::round(v)) ? itos((int64_t)Math::round(v)) : String::num(v, 2);
}

static String split_basis(float p_percent, float p_extra) {
	const String pct = String::num(Math::snapped(p_percent, 0.001), 3) + "%";
	return p_extra > 0.0f ? "calc(" + pct + " - " + String::num(p_extra, 2) + "px)" : pct;
}

// Sizes the primary pane to p_percent of the container (inside aria-valuemin and aria-valuemax, and what the panes' own min and max sizes
// allow). `change` first (cancelable). True when the size changed.
bool Widgets::split_set(HtmlView &p_view, NodeId p_sep, float p_percent, bool p_notify, bool p_ignore_range) {
	p_view._update_if_pending();
	SplitInfo info;
	if (!split_info(p_view, p_sep, info)) {
		return false;
	}
	const float target = p_ignore_range ? CLAMP(p_percent, 0.0f, 100.0f) : CLAMP(p_percent, info.vmin, info.vmax);
	const float old_value = split_value(p_view, p_sep, info);
	if (Math::abs(target - old_value) < 0.005f) {
		return false;
	}
	Dom &dom = p_view.dom;
	if (p_notify) {
		Ref<HtmlEvent> ev = p_view._new_event("change", p_sep, false, true);
		ev->old_value = Math::snapped(old_value, 0.01);
		ev->new_value = Math::snapped(target, 0.01);
		if (!p_view.dispatch_event(ev, p_sep) || !dom.is_alive(p_sep)) {
			return false;
		}
	}
	p_view.style_engine.set_inline_property(dom, info.primary, SNAME("flex-grow"), "0");
	p_view.style_engine.set_inline_property(dom, info.primary, SNAME("flex-shrink"), "1");
	p_view.style_engine.set_inline_property(dom, info.primary, SNAME("flex-basis"), split_basis(target, info.extra));
	p_view.queue_update();
	p_view.update_now();
	SplitInfo after;
	if (split_info(p_view, p_sep, after)) {
		set_attr(p_view, p_sep, "aria-valuenow", number_text(split_value(p_view, p_sep, after)));
	}
	return true;
}

static String &split_file_ref() {
	static String path = "user://html_ui_splits.cfg";
	return path;
}

static String split_file() {
	return split_file_ref();
}

void Widgets::set_persist_path_for_test(const String &p_path) {
	split_file_ref() = p_path.is_empty() ? String("user://html_ui_splits.cfg") : p_path;
}

void Widgets::split_save(HtmlView &p_view, NodeId p_sep, float p_percent) {
	const String *key = p_view.dom.get_attribute(p_sep, SNAME("data-persist"));
	if (!key || key->strip_edges().is_empty()) {
		return;
	}
	Ref<ConfigFile> cf;
	cf.instantiate();
	cf->load(split_file());
	cf->set_value("splits", key->strip_edges(), Math::snapped(p_percent, 0.01));
	cf->save(split_file());
}

// A splitter at load: the size it saved last time (data-persist), else aria-valuenow, becomes the primary pane's size.
void Widgets::split_load(HtmlView &p_view, NodeId p_sep) {
	Dom &dom = p_view.dom;
	NodeId primary = first_token_id(p_view, p_sep, "aria-controls");
	if (primary == INVALID_NODE) {
		primary = prev_element(p_view, p_sep);
	}
	if (primary == INVALID_NODE || dom.get(primary).parent != dom.get(p_sep).parent) {
		return;
	}
	double percent = 0.0;
	bool have = false;
	if (const String *key = dom.get_attribute(p_sep, SNAME("data-persist"))) {
		Ref<ConfigFile> cf;
		cf.instantiate();
		if (!key->strip_edges().is_empty() && cf->load(split_file()) == OK && cf->has_section_key("splits", key->strip_edges())) {
			percent = cf->get_value("splits", key->strip_edges());
			have = true;
		}
	}
	if (!have) {
		const String *now = dom.get_attribute(p_sep, SNAME("aria-valuenow"));
		if (!now || !now->strip_edges().is_numeric()) {
			return;
		}
		percent = now->strip_edges().to_float();
	}
	percent = CLAMP(percent, 0.0, 100.0);
	set_attr(p_view, p_sep, "aria-valuenow", number_text(percent));
	p_view.style_engine.set_inline_property(dom, primary, SNAME("flex-grow"), "0");
	p_view.style_engine.set_inline_property(dom, primary, SNAME("flex-shrink"), "1");
	p_view.style_engine.set_inline_property(dom, primary, SNAME("flex-basis"), split_basis((float)percent, 0.0f));
}

bool Widgets::split_key(HtmlView &p_view, NodeId p_sep, Key p_key, bool p_pad) {
	if (p_pad && !(p_view.rare.is_made() && p_view.rare->widgets.grabbed == p_sep)) {
		return false; // the pad's directions move the focus until the splitter is grabbed
	}
	p_view._update_if_pending();
	SplitInfo info;
	if (!split_info(p_view, p_sep, info)) {
		return false;
	}
	const Key along_back = info.main_x ? Key::LEFT : Key::UP;
	const Key along_forward = info.main_x ? Key::RIGHT : Key::DOWN;
	const float value = split_value(p_view, p_sep, info);
	float step = 5.0f;
	if (const String *s = p_view.dom.get_attribute(p_sep, SNAME("data-step"))) {
		if (s->strip_edges().is_numeric() && s->strip_edges().to_float() > 0.0) {
			step = s->strip_edges().to_float();
		}
	}
	bool changed = false;
	if (p_key == along_back || p_key == along_forward) {
		float sign = p_key == along_forward ? 1.0f : -1.0f; // the way the divider moves on screen
		if (info.primary_after) {
			sign = -sign;
		}
		if (info.flip) {
			sign = -sign;
		}
		changed = split_set(p_view, p_sep, value + sign * step, true);
	} else if (p_key == Key::HOME) {
		changed = split_set(p_view, p_sep, info.vmin, true);
	} else if (p_key == Key::END) {
		changed = split_set(p_view, p_sep, info.vmax, true);
	} else if (p_key == Key::ENTER || p_key == Key::KP_ENTER) {
		Widgets &w = p_view.rare.make().widgets;
		if (value > 0.5f) {
			w.collapsed_from[p_sep] = value;
			changed = split_set(p_view, p_sep, 0.0f, true, true);
		} else {
			const float back = w.collapsed_from.has(p_sep) ? w.collapsed_from[p_sep] : MAX(info.vmin, 50.0f);
			changed = split_set(p_view, p_sep, back, true, true);
		}
	} else {
		return false;
	}
	if (changed) {
		SplitInfo after;
		if (split_info(p_view, p_sep, after)) {
			split_save(p_view, p_sep, split_value(p_view, p_sep, after));
		}
	}
	return true;
}

bool Widgets::mouse_press(HtmlView &p_view, NodeId p_node, const Ref<InputEventMouseButton> &p_event) {
	if (p_event->get_button_index() != MouseButton::LEFT) {
		return false;
	}
	Dom &dom = p_view.dom;
	NodeId sep = INVALID_NODE;
	NodeId a = p_node;
	for (int depth = 0; depth < 4 && a != INVALID_NODE && dom.is_alive(a) && dom.get(a).type == NODE_ELEMENT; depth++, a = dom.get(a).parent) {
		if (is_splitter(p_view, a)) {
			sep = a;
			break;
		}
	}
	if (sep == INVALID_NODE) {
		return false;
	}
	SplitInfo info;
	if (!split_info(p_view, sep, info)) {
		return false;
	}
	Drag &d = p_view.rare.make().widgets.drag;
	d.active = true;
	d.node = sep;
	d.generation = dom.get(sep).generation;
	d.press = p_event->get_position();
	d.start_size = info.primary_size;
	d.touch = -1;
	return true;
}

void Widgets::drag_to(HtmlView &p_view, const Vector2 &p_position) {
	if (!drag.active || !p_view.dom.is_alive(drag.node, drag.generation)) {
		drag.active = false;
		return;
	}
	SplitInfo info;
	if (!split_info(p_view, drag.node, info)) {
		return;
	}
	float delta = info.main_x ? p_position.x - drag.press.x : p_position.y - drag.press.y;
	if (info.primary_after) {
		delta = -delta;
	}
	if (info.flip) {
		delta = -delta;
	}
	split_set(p_view, drag.node, (drag.start_size + delta) / info.container_size * 100.0f, true);
}

void Widgets::drag_end(HtmlView &p_view) {
	if (!drag.active) {
		return;
	}
	drag.active = false;
	if (p_view.dom.is_alive(drag.node, drag.generation)) {
		SplitInfo info;
		if (split_info(p_view, drag.node, info)) {
			split_save(p_view, drag.node, split_value(p_view, drag.node, info));
		}
	}
}

bool Widgets::mouse_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event) {
	if (!drag.active || drag.touch >= 0) {
		return false;
	}
	if (!p_event->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
		drag_end(p_view); // the release was missed (the pointer left the window)
		return false;
	}
	drag_to(p_view, p_event->get_position());
	return true;
}

bool Widgets::mouse_release(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event) {
	if (drag.active && drag.touch < 0 && p_event->get_button_index() == MouseButton::LEFT) {
		drag_end(p_view);
	}
	return false; // pointerup, mouseup and the click are the page's as ever
}

// A finger on a splitter, where Godot does not make mouse events of touches (with the emulation on, the mouse path above has it).
bool Widgets::touch_input(HtmlView &p_view, const Ref<InputEvent> &p_event) {
	Input *input = Input::get_singleton();
	if (!input || input->is_emulating_mouse_from_touch()) {
		return false;
	}
	Ref<InputEventScreenTouch> t = p_event;
	Ref<InputEventScreenDrag> sd = p_event;
	if (t.is_valid() && t->is_pressed()) {
		p_view._update_if_pending();
		Dom &dom = p_view.dom;
		NodeId sep = INVALID_NODE;
		NodeId a = p_view._node_at(t->get_position());
		for (int depth = 0; depth < 4 && a != INVALID_NODE && dom.is_alive(a) && dom.get(a).type == NODE_ELEMENT; depth++, a = dom.get(a).parent) {
			if (is_splitter(p_view, a)) {
				sep = a;
				break;
			}
		}
		SplitInfo info;
		if (sep == INVALID_NODE || !split_info(p_view, sep, info)) {
			return false;
		}
		Drag &d = p_view.rare.make().widgets.drag;
		d.active = true;
		d.node = sep;
		d.generation = dom.get(sep).generation;
		d.press = t->get_position();
		d.start_size = info.primary_size;
		d.touch = t->get_index();
		p_view.focus_node(sep, false);
		return true;
	}
	if (!p_view.rare.is_made()) {
		return false;
	}
	Widgets &w = p_view.rare->widgets;
	if (!w.drag.active || w.drag.touch < 0) {
		return false;
	}
	if (t.is_valid() && !t->is_pressed() && t->get_index() == w.drag.touch) {
		w.drag_end(p_view);
		return true;
	}
	if (sd.is_valid() && sd->get_index() == w.drag.touch) {
		w.drag_to(p_view, sd->get_position());
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// The hooks

bool Widgets::key_down(HtmlView &p_view, NodeId p_focus, const Ref<InputEventKey> &p_event) {
	Dom &dom = p_view.dom;
	if (p_focus == INVALID_NODE || !dom.is_alive(p_focus)) {
		return false;
	}
	const Key kc = p_event->get_keycode();
	if ((kc == Key::PAGEUP || kc == Key::PAGEDOWN) && p_event->is_ctrl_pressed() && !p_event->is_alt_pressed() && !p_event->is_shift_pressed()) {
		const NodeId tl = tablist_for(p_view, p_focus);
		if (tl != INVALID_NODE) {
			const bool on_tab = dom.has_attribute(p_focus, SNAME("role")) && role_of(p_view, p_focus) == "tab";
			step_tabs(p_view, tl, kc == Key::PAGEDOWN ? 1 : -1, on_tab, true);
			return true;
		}
	}
	if (p_event->is_ctrl_pressed() || p_event->is_alt_pressed() || p_event->is_meta_pressed()) {
		return false;
	}
	if (!dom.has_attribute(p_focus, SNAME("role"))) {
		return false;
	}
	const String role = role_of(p_view, p_focus);
	if (role == "tab") {
		return tab_key(p_view, p_focus, kc);
	}
	if (is_menuitem_role(role)) {
		return menu_key(p_view, p_focus, p_event, kc);
	}
	if (role == "separator" && is_splitter(p_view, p_focus)) {
		return split_key(p_view, p_focus, kc, false);
	}
	return false;
}

bool Widgets::pad_step(HtmlView &p_view, NodeId p_focus, Key p_key) {
	Dom &dom = p_view.dom;
	if (p_focus == INVALID_NODE || !dom.is_alive(p_focus) || !dom.has_attribute(p_focus, SNAME("role"))) {
		return false;
	}
	p_view._update_if_pending();
	const String role = role_of(p_view, p_focus);
	if (role == "tab") {
		return tab_key(p_view, p_focus, p_key);
	}
	if (is_menuitem_role(role)) {
		return menu_key(p_view, p_focus, Ref<InputEventKey>(), p_key);
	}
	if (role == "separator" && is_splitter(p_view, p_focus)) {
		return split_key(p_view, p_focus, p_key, true);
	}
	return false;
}

bool Widgets::pad_shoulder(HtmlView &p_view, bool p_next) {
	p_view._update_if_pending();
	const NodeId focus = p_view.get_focused_node();
	const NodeId tl = tablist_for(p_view, focus);
	if (tl == INVALID_NODE) {
		return false;
	}
	const bool on_tab = focus != INVALID_NODE && ancestor_role(p_view, focus, "tablist", true) == tl && role_of(p_view, focus) == "tab";
	step_tabs(p_view, tl, p_next ? 1 : -1, on_tab, true);
	return true;
}

bool Widgets::pad_accept(HtmlView &p_view, NodeId p_focus) {
	if (!is_splitter(p_view, p_focus)) {
		return false;
	}
	Widgets &w = p_view.rare.make().widgets;
	if (w.grabbed == p_focus) {
		w.grabbed = INVALID_NODE;
		p_view.dom.remove_attribute(p_focus, SNAME("data-grabbed"));
	} else {
		w.grabbed = p_focus;
		w.grabbed_generation = p_view.dom.get(p_focus).generation;
		p_view.dom.set_attribute(p_focus, SNAME("data-grabbed"), "true");
	}
	p_view.queue_update();
	return true;
}

bool Widgets::pad_cancel(HtmlView &p_view) {
	if (!p_view.rare.is_made() || p_view.rare->widgets.grabbed == INVALID_NODE) {
		return false;
	}
	Widgets &w = p_view.rare->widgets;
	if (p_view.dom.is_alive(w.grabbed, w.grabbed_generation)) {
		p_view.dom.remove_attribute(w.grabbed, SNAME("data-grabbed"));
	}
	w.grabbed = INVALID_NODE;
	p_view.queue_update();
	return true;
}

bool Widgets::pad_back(HtmlView &p_view) {
	if (p_view.popovers.is_empty() || !p_view._alive(p_view.focused)) {
		return false;
	}
	const NodeId pop = containing_popover(p_view, p_view.focused.id);
	if (pop == INVALID_NODE || role_of(p_view, pop) != "menu") {
		return false;
	}
	p_view.popover_hide(pop);
	return true;
}

void Widgets::focus_left(HtmlView &p_view, NodeId p_old) {
	if (p_view.rare.is_made() && p_view.rare->widgets.grabbed == p_old && p_old != INVALID_NODE) {
		pad_cancel(p_view);
	}
}

bool Widgets::click(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	if (!dom.has_attribute(p_node, SNAME("role"))) {
		return false;
	}
	const String role = role_of(p_view, p_node);
	if (role == "tab") {
		const NodeId tl = ancestor_role(p_view, p_node, "tablist");
		if (tl == INVALID_NODE) {
			return false;
		}
		LocalVector<NodeId> tabs;
		tabs_of(p_view, tl, tabs);
		for (uint32_t i = 0; i < tabs.size(); i++) {
			if (tabs[i] == p_node) {
				select_tab(p_view, tl, (int)i, false, false);
				return true;
			}
		}
		return false;
	}
	if (is_menuitem_role(role)) {
		return activate_menuitem(p_view, p_node, role);
	}
	return false;
}

void Widgets::sync_document(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	const NodeId doc = dom.get_document();
	for (NodeId n = dom.next_in_tree_order(doc, doc); n != INVALID_NODE; n = dom.next_in_tree_order(n, doc)) {
		if (dom.get(n).type != NODE_ELEMENT || !dom.has_attribute(n, SNAME("role"))) {
			continue;
		}
		const String role = role_of(p_view, n);
		if (role == "tablist") {
			sync_tablist(p_view, n);
		} else if (role == "separator" && is_splitter(p_view, n)) {
			split_load(p_view, n);
		}
	}
}

void Widgets::clear() {
	drag = Drag();
	grabbed = INVALID_NODE;
	typeahead = String();
	collapsed_from.clear();
}
