/**************************************************************************/
/*  html_view_tooltip.cpp                                                 */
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

#include "html_view_tooltip.h"

#include "html_view.h"

using namespace HtmlUI;

// The nearest element from p_node up that has a `title` attribute, when what it says shows something: an empty title on an inner
// element cancels the one outside it (HTML Standard 3.2.6.2).
NodeId Tooltips::_title_owner(const HtmlView &p_view, NodeId p_node) const {
	static const StringName title("title");
	const Dom &dom = p_view.dom;
	for (NodeId n = p_node; n != INVALID_NODE && dom.is_alive(n); n = dom.get(n).parent) {
		if (dom.get(n).type != NODE_ELEMENT || dom.get(n).internal) {
			continue;
		}
		if (dom.has_attribute(n, title)) {
			return dom.get_display_attribute(n, title).strip_edges().is_empty() ? INVALID_NODE : n;
		}
	}
	return INVALID_NODE;
}

void Tooltips::hover_changed(HtmlView &p_view, NodeId p_node) {
	const NodeId now = p_view.title_tooltips && p_node != INVALID_NODE ? _title_owner(p_view, p_node) : INVALID_NODE;
	const bool same = now != INVALID_NODE && now == owner && p_view.dom.is_alive(owner, owner_generation);
	if (same) {
		return; // still over what has the title (a child of it, or another)
	}
	_hide(p_view);
	owner = now;
	owner_generation = now != INVALID_NODE ? p_view.dom.get(now).generation : 0;
	waited = 0.0;
	waiting = now != INVALID_NODE;
	suppressed = false;
}

void Tooltips::tick(HtmlView &p_view, double p_delta) {
	if (part != INVALID_NODE) {
		// The owner went, or its title changed or was taken away.
		const Dom &dom = p_view.dom;
		if (!dom.is_alive(owner, owner_generation) || !dom.is_alive(part, part_generation)) {
			_hide(p_view);
			owner = INVALID_NODE;
			return;
		}
		if (dom.get_version() == checked_version && dom.get_localization_generation() == checked_language) {
			return; // nothing in the page or the language changed since the title was read: it is still the one showing
		}
		const String now = dom.get_display_attribute(owner, SNAME("title"));
		if (now.strip_edges().is_empty()) {
			_hide(p_view);
			owner = INVALID_NODE;
		} else if (now != shown_title) {
			_hide(p_view);
			waiting = true;
			waited = p_view.tooltip_delay; // its words changed under the pointer: show the new ones at once
		} else {
			checked_version = dom.get_version();
			checked_language = dom.get_localization_generation();
		}
		return;
	}
	if (!waiting || suppressed || !p_view.title_tooltips) {
		return;
	}
	if (!p_view.dom.is_alive(owner, owner_generation)) {
		waiting = false;
		owner = INVALID_NODE;
		return;
	}
	waited += p_delta;
	if (waited >= p_view.tooltip_delay) {
		waiting = false;
		_show(p_view);
	}
}

void Tooltips::dismiss(HtmlView &p_view) {
	_hide(p_view);
	waiting = false;
	suppressed = owner != INVALID_NODE;
}

void Tooltips::_show(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	const NodeId root = p_view._root_element();
	const String title = dom.get_display_attribute(owner, SNAME("title"));
	if (root == INVALID_NODE || title.strip_edges().is_empty()) {
		return;
	}
	const NodeId tip = dom.create_internal(root, SNAME("-godot-pe-tooltip"));
	const NodeId text = dom.create_text(title);
	dom.get_mut(text).internal = true;
	dom.append_child(tip, text);
	dom.top_layer_add(tip);
	dom.set_implicit_anchor(tip, owner);
	part = tip;
	part_generation = dom.get(tip).generation;
	shown_title = title;
	checked_version = UINT64_MAX;
	side = 255;
	p_view.queue_update();
}

void Tooltips::_hide(HtmlView &p_view) {
	waiting = false;
	if (part == INVALID_NODE) {
		return;
	}
	Dom &dom = p_view.dom;
	const NodeId tip = part;
	part = INVALID_NODE;
	shown_title = String();
	checked_version = UINT64_MAX;
	if (dom.is_alive(tip, part_generation)) {
		p_view.notify_subtree_removed(tip);
		dom.destroy_subtree(tip);
	}
	p_view.queue_update();
}

bool Tooltips::sync_side(HtmlView &p_view) {
	if (part == INVALID_NODE) {
		return false;
	}
	Dom &dom = p_view.dom;
	if (!dom.is_alive(part, part_generation)) {
		part = INVALID_NODE;
		return false;
	}
	const NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(part);
	if (!it) {
		return false;
	}
	const HashMap<BoxId, LayoutTree::AnchorPlacement>::ConstIterator pl = p_view.layout_tree.anchor_placement.find(it->value);
	const uint8_t now = pl ? pl->value.side : (uint8_t)ANCHOR_SIDE_NONE;
	if (now == side) {
		return false;
	}
	side = now;
	static const char *names[] = { "none", "top", "right", "bottom", "left", "overlap" };
	dom.set_attribute(part, SNAME("data-side"), now < 6 ? names[now] : "none");
	return true;
}
