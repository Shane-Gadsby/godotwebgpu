/**************************************************************************/
/*  standin_style_dom.cpp                                                 */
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

// STAND-IN until the parse (Dom) and style (StyleResult, Length) work packages land: delete this file then.
// Minimal, weak definitions of just what the flow package's code and tests call, so the module links on its own.

#include "layout_internal.h"

#define HU_WEAK __attribute__((weak))

namespace HtmlUI {

// ---- Dom ----

HU_WEAK Dom::Dom() {
	Node doc;
	doc.type = NODE_DOCUMENT;
	nodes.push_back(doc);
}

HU_WEAK void Dom::clear() {
	nodes.clear();
	free_list.clear();
	id_index.clear();
	Node doc;
	doc.type = NODE_DOCUMENT;
	nodes.push_back(doc);
	version++;
}

HU_WEAK void Dom::_mark_dirty_up(NodeId, uint8_t) {
	version++;
}

HU_WEAK NodeId Dom::get_document_element() const {
	for (NodeId c = nodes[0].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
		if (nodes[c].type == NODE_ELEMENT) {
			return c;
		}
	}
	return INVALID_NODE;
}

HU_WEAK NodeId Dom::create_element(const StringName &p_tag) {
	Node n;
	n.type = NODE_ELEMENT;
	n.tag = p_tag;
	nodes.push_back(n);
	return nodes.size() - 1;
}

HU_WEAK NodeId Dom::create_text(const String &p_text) {
	Node n;
	n.type = NODE_TEXT;
	n.text = p_text;
	nodes.push_back(n);
	return nodes.size() - 1;
}

HU_WEAK void Dom::append_child(NodeId p_parent, NodeId p_child) {
	Node &p = nodes[p_parent];
	Node &c = nodes[p_child];
	c.parent = p_parent;
	c.prev_sibling = p.last_child;
	c.next_sibling = INVALID_NODE;
	if (p.last_child != INVALID_NODE) {
		nodes[p.last_child].next_sibling = p_child;
	} else {
		p.first_child = p_child;
	}
	nodes[p_parent].last_child = p_child;
}

HU_WEAK const String *Dom::get_attribute(NodeId p_node, const StringName &p_name) const {
	for (const Attribute &a : nodes[p_node].attributes) {
		if (a.name == p_name) {
			return &a.value;
		}
	}
	return nullptr;
}

HU_WEAK bool Dom::has_attribute(NodeId p_node, const StringName &p_name) const {
	return get_attribute(p_node, p_name) != nullptr;
}

HU_WEAK void Dom::set_attribute(NodeId p_node, const StringName &p_name, const String &p_value) {
	for (Attribute &a : nodes[p_node].attributes) {
		if (a.name == p_name) {
			a.value = p_value;
			return;
		}
	}
	Attribute a;
	a.name = p_name;
	a.value = p_value;
	nodes[p_node].attributes.push_back(a);
}

HU_WEAK String Dom::get_text_content(NodeId p_node) const {
	if (nodes[p_node].type == NODE_TEXT) {
		return nodes[p_node].text;
	}
	String s;
	for (NodeId c = nodes[p_node].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
		s += get_text_content(c);
	}
	return s;
}

// ---- Length / ComputedStyle / StyleResult ----

HU_WEAK float Length::resolve(float p_basis) const {
	if (kind != FIXED) {
		return 0.0f;
	}
	return px + (p_basis > 0.0f ? p_basis * percent / 100.0f : 0.0f);
}

HU_WEAK float ComputedStyle::computed_line_height() const {
	switch (line_height.kind) {
		case LineHeight::NUMBER:
			return line_height.value * font_size;
		case LineHeight::LENGTH:
			return line_height.value;
		default:
			return font_size * 1.15f;
	}
}

HU_WEAK const ComputedStyle *StyleResult::get(const Dom &p_dom, NodeId p_node) const {
	if (!p_dom.is_alive(p_node)) {
		return nullptr;
	}
	const Node &n = p_dom.get(p_node);
	if (n.type == NODE_TEXT || n.type == NODE_COMMENT) {
		return n.parent == INVALID_NODE ? nullptr : get(p_dom, n.parent);
	}
	if (n.style_index < 0 || n.style_index >= styles.size()) {
		return nullptr;
	}
	return &styles[n.style_index];
}

HU_WEAK const ComputedStyle *StyleResult::get_pseudo(NodeId p_element, PseudoElement p_which) const {
	for (int i = 0; i < pseudo_styles.size(); i++) {
		if (pseudo_styles[i].element == p_element && pseudo_styles[i].which == p_which && pseudo_styles[i].style_index >= 0) {
			return &styles[pseudo_styles[i].style_index];
		}
	}
	return nullptr;
}

} // namespace HtmlUI
