/**************************************************************************/
/*  html_dom.cpp                                                          */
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

#include "html_dom.h"

#include "../css/css_stats.h"

#include "core/error/error_macros.h"
#include "core/variant/variant.h"

namespace HtmlUI {

static constexpr uint8_t DIRTY_ALL_OWN = DIRTY_STYLE | DIRTY_LAYOUT | DIRTY_PAINT;

// Attributes that only selectors read: a change restyles the element, and the style engine marks layout and paint dirty
// when a computed value that matters to them changed. Any other attribute (src, width, colspan, value, type, ...) can
// change the box without changing a computed style, so it keeps marking layout dirty itself.
static bool _attribute_affects_only_style(const StringName &p_name) {
	static const StringName class_name("class"), id_name("id"), style_name("style"), title_name("title"), tabindex_name("tabindex"), role_name("role");
	if (p_name == class_name || p_name == id_name || p_name == style_name || p_name == title_name || p_name == tabindex_name || p_name == role_name) {
		return true;
	}
	const String s = p_name;
	return s.begins_with("data-") || s.begins_with("aria-");
}

// An attribute that no style code reads but a selector can: a write marks the element for a restyle only when a selector reads it from
// that element (Dom::_mark_style_maybe()). The attributes the engine itself gives a meaning (data-godot-*, data-vt-*, data-tr*) stay out.
bool attribute_read_by_selectors_only(const StringName &p_name) {
	static const StringName title_name("title"), tabindex_name("tabindex"), role_name("role");
	if (p_name == title_name || p_name == tabindex_name || p_name == role_name) {
		return true;
	}
	const String s = p_name;
	if (s.begins_with("aria-")) {
		return true;
	}
	return s.begins_with("data-") && !s.begins_with("data-godot-") && !s.begins_with("data-vt") && !s.begins_with("data-tr");
}

// An attribute that decides whether, and how, the text below an element is translated.
static bool _attribute_affects_localization(const StringName &p_name) {
	static const StringName translate_name("translate");
	return p_name == translate_name || String(p_name).begins_with("data-tr");
}

static _FORCE_INLINE_ bool _is_ascii_ws(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\f' || p_c == '\r';
}

// Attribute and tag names are lower-case for HTML elements; script input is normalised here, the parser's is already.
String normalize_attribute_name(const String &p_name) {
	String lower = p_name.to_lower();
	// binding: the class name after `bind:class.` keeps its case, and so does a custom property after `bind:style.--` (both are case-sensitive)
	static const char *prefixes[] = { "bind:class.", "bind:style.--" };
	for (const char *prefix : prefixes) {
		const int n = (int)strlen(prefix);
		if (lower.length() > n && lower.begins_with(prefix)) {
			return lower.substr(0, n) + p_name.substr(n);
		}
	}
	return lower;
}

static thread_local uint64_t g_name_normalisations = 0; // tests: names read for capital letters on this thread (Dom::get_name_normalisation_count())

static StringName _lower_name(const StringName &p_name) {
	g_name_normalisations++;
	const char32_t *s = p_name.get_data();
	for (; *s; s++) {
		if (*s >= 'A' && *s <= 'Z') {
			return StringName(normalize_attribute_name(String(p_name)));
		}
	}
	return p_name;
}

Dom::Dom() {
	clear();
}

void Dom::clear() {
	// Every slot goes to the free list with a bumped generation, so a stale (index, generation) handle from before the
	// clear can never match a node made after it.
	free_list.clear();
	released_styles.clear();
	destroyed_elements.clear();
	compat_mode = COMPAT_NO_QUIRKS;
	const uint32_t count = nodes.size();
	if (count == 0) {
		nodes.push_back(Node());
	}
	for (uint32_t i = 0; i < nodes.size(); i++) {
		const uint32_t generation = nodes[i].generation + (nodes[i].type == NODE_FREE ? 0 : 1);
		nodes[i] = Node();
		nodes[i].generation = generation;
	}
	// Lowest indices are allocated first.
	for (uint32_t i = nodes.size() - 1; i >= 1; i--) {
		free_list.push_back(i);
	}
	nodes[0].type = NODE_DOCUMENT;
	dirty_nodes.clear();
	moved_nodes.clear();
	display_cache.clear();
	_source_clear();
	_set_dirty(0, DIRTY_ALL_OWN, true);
	id_index.clear();
	id_index_dirty = true;
	registry_dirty[0] = registry_dirty[1] = true;
	video_nodes.clear();
	if (!top_layer.is_empty()) {
		top_layer.clear();
		top_layer_version++;
	}
	implicit_anchors.clear();
	_bump_unlogged();
}

// ---- Top layer ----

void Dom::top_layer_add(NodeId p_element) {
	ERR_FAIL_COND(!is_alive(p_element) || nodes[p_element].type != NODE_ELEMENT);
	const int at = top_layer.find(p_element);
	if (at >= 0) {
		if (at == (int)top_layer.size() - 1) {
			return;
		}
		top_layer.remove_at(at);
	}
	top_layer.push_back(p_element);
	top_layer_version++;
	set_state(p_element, STATE_TOP_LAYER, true);
	_mark_dirty_up(p_element, DIRTY_LAYOUT | DIRTY_PAINT);
	_bump_unlogged();
}

void Dom::top_layer_remove(NodeId p_element) {
	const int at = top_layer.find(p_element);
	if (at < 0) {
		return;
	}
	top_layer.remove_at(at);
	top_layer_version++;
	if (is_alive(p_element)) {
		set_state(p_element, STATE_TOP_LAYER, false);
		_mark_dirty_up(p_element, DIRTY_LAYOUT | DIRTY_PAINT);
	}
	_bump_unlogged();
}

void Dom::set_implicit_anchor(NodeId p_element, NodeId p_anchor) {
	ERR_FAIL_COND(!is_alive(p_element));
	if (p_anchor == INVALID_NODE) {
		if (implicit_anchors.erase(p_element)) {
			_mark_dirty_up(p_element, DIRTY_LAYOUT | DIRTY_PAINT);
			_bump_unlogged();
		}
		return;
	}
	const HashMap<NodeId, NodeId>::Iterator it = implicit_anchors.find(p_element);
	if (it && it->value == p_anchor) {
		return;
	}
	implicit_anchors[p_element] = p_anchor;
	_mark_dirty_up(p_element, DIRTY_LAYOUT | DIRTY_PAINT);
	_bump_unlogged();
}

NodeId Dom::get_implicit_anchor(NodeId p_element) const {
	const HashMap<NodeId, NodeId>::ConstIterator it = implicit_anchors.find(p_element);
	return it && is_alive(it->value) && nodes[it->value].type == NODE_ELEMENT ? it->value : INVALID_NODE;
}

// An element that leaves the document (or is moved) leaves the top layer, and so does everything below it.
void Dom::_top_layer_prune(NodeId p_removed_root) {
	for (int i = (int)top_layer.size() - 1; i >= 0; i--) {
		const NodeId n = top_layer[i];
		bool inside = false;
		for (NodeId a = n; a != INVALID_NODE; a = nodes[a].parent) {
			if (a == p_removed_root) {
				inside = true;
				break;
			}
		}
		if (inside) {
			top_layer_remove(n);
		}
	}
}

// ---- Dirty marking ----

void Dom::_log_invalidation(NodeId p_node, InvalidationKind p_kind, const StringName &p_name, uint32_t p_state_bits) {
	if (nodes[p_node].style_index < 0 && !is_inclusive_ancestor(0, p_node)) {
		return; // A node that was never styled and is not in the page (a row being built): it restyles whole when it is put in, and nothing else reads it.
	}
	// The log may hold a quarter of the nodes (and 1,024 at least): past that a full restyle costs no more than reading it.
	if (style_invalidations.size() >= MAX(1024u, nodes.size() / 4)) {
		invalidations_overflowed = true; // Nobody is consuming them (a Dom without a style engine): stop growing.
		return;
	}
	StyleInvalidation inv;
	inv.node = p_node;
	inv.kind = p_kind;
	inv.name = p_name;
	inv.state_bits = p_state_bits;
	style_invalidations.push_back(inv);
}

// Text under a dir=auto element decides its direction (HTML, "auto directionality"), so a change of the text, or of the
// nodes holding it, restyles that element (and with it what `:dir()` and inheritance read below). Walks up from p_element
// to the first element with an explicit direction, since nothing above it reads the text beneath that one.
void Dom::_invalidate_dir_auto_from(NodeId p_element) {
	if (!dir_auto_possible) {
		return;
	}
	static const StringName dir_name("dir");
	static const StringName bdi_tag("bdi");
	for (NodeId n = p_element; n != INVALID_NODE; n = nodes[n].parent) {
		if (nodes[n].type != NODE_ELEMENT) {
			continue;
		}
		bool is_auto = nodes[n].tag == bdi_tag;
		for (const Attribute &a : nodes[n].attributes) {
			if (a.name == dir_name) {
				const String v = a.value.strip_edges().to_lower();
				if (v == "ltr" || v == "rtl") {
					return;
				}
				is_auto = v == "auto" || is_auto;
				break;
			}
		}
		if (is_auto) {
			_log_invalidation(n, INVALIDATE_ATTRIBUTE, dir_name);
			_mark_dirty_up(n, DIRTY_STYLE);
		}
	}
}

void Dom::_log_class_difference(NodeId p_node, const LocalVector<StringName> &p_before, const LocalVector<StringName> &p_after) {
	for (const StringName &c : p_before) {
		if (!p_after.has(c)) {
			_log_invalidation(p_node, INVALIDATE_CLASS, c);
		}
	}
	for (const StringName &c : p_after) {
		if (!p_before.has(c)) {
			_log_invalidation(p_node, INVALIDATE_CLASS, c);
		}
	}
}

void Dom::_mark_dirty_up(NodeId p_node, uint8_t p_flags, bool p_moved_only) {
	if (!is_alive(p_node)) {
		return;
	}
	// Whoever marks a node layout or paint dirty means the node itself (its ancestors only learn that something below changed).
	_set_dirty(p_node, p_flags | ((p_flags & DIRTY_LAYOUT) ? DIRTY_LAYOUT_SELF : 0), (p_flags & DIRTY_PAINT) != 0, p_moved_only);

	// What an ancestor learns: a descendant needs style (DIRTY_CHILD_STYLE), and the geometry or pixels under it changed.
	uint8_t up = p_flags & (DIRTY_LAYOUT | DIRTY_PAINT | DIRTY_CHILD_STYLE);
	if (p_flags & DIRTY_STYLE) {
		up |= DIRTY_CHILD_STYLE;
	}
	if (!up) {
		return;
	}
	_climb_dirty(p_node, up);
}

// Gives every ancestor of p_node the bits p_up. A climb stops at an ancestor that an earlier climb of this epoch took the same bits through
// (and that still carries them): what is above it has them already, so a thousand marks under one parent walk the path once. Anything that
// clears dirty bits ends the epoch (note_dirty_cleared()).
void Dom::_climb_dirty(NodeId p_node, uint8_t p_up) {
	Node &self = nodes[p_node];
	if (self.climb_epoch == dirty_epoch && (self.climbed & p_up) == p_up && (self.dirty & p_up) == p_up) {
		return;
	}
	if (self.climb_epoch != dirty_epoch) {
		self.climb_epoch = dirty_epoch;
		self.climbed = 0;
	}
	self.climbed |= p_up;
	for (NodeId p = self.parent; p != INVALID_NODE; p = nodes[p].parent) {
		Node &a = nodes[p];
		if (a.climb_epoch == dirty_epoch && (a.climbed & p_up) == p_up && (a.dirty & p_up) == p_up) {
			break;
		}
		dirty_ancestor_steps++;
		_set_dirty(p, p_up);
		if (a.climb_epoch != dirty_epoch) {
			a.climb_epoch = dirty_epoch;
			a.climbed = 0;
		}
		a.climbed |= p_up;
	}
}

// A state flip or an attribute write that only selectors can read: the node restyles (DIRTY_STYLE, as for any write) unless the style engine
// finds that no selector reads it from this element (it then takes the bit off again: Node::style_maybe).
void Dom::_mark_style_maybe(NodeId p_node) {
	if (!is_alive(p_node)) {
		return;
	}
	const bool was_dirty = (nodes[p_node].dirty & DIRTY_STYLE) != 0;
	const bool was_maybe = nodes[p_node].style_maybe;
	_mark_dirty_up(p_node, DIRTY_STYLE); // (ends style_maybe, as every other write of DIRTY_STYLE does)
	if (was_maybe) {
		nodes[p_node].style_maybe = true; // another flip or write of the same kind
	} else if (!was_dirty && style_maybe_nodes.size() < MAX_STYLE_MAYBE) {
		nodes[p_node].style_maybe = true;
		style_maybe_nodes.push_back(p_node);
	}
}

// A child came or went: the parent's own box is what it was, only its list of children changed (DIRTY_CHILD_LIST), and what is above
// it learns that something below changed, as ever.
void Dom::_mark_child_list_dirty(NodeId p_parent) {
	if (!is_alive(p_parent)) {
		return;
	}
	constexpr uint8_t up = DIRTY_LAYOUT | DIRTY_PAINT | DIRTY_CHILD_STYLE;
	_set_dirty(p_parent, up | DIRTY_CHILD_LIST, true);
	_climb_dirty(p_parent, up);
}

static thread_local uint64_t g_subtree_visits = 0; // nodes a whole-subtree dirty mark walked through (a work counter for the tests)

uint64_t Dom::get_subtree_visits() {
	return g_subtree_visits;
}

void Dom::_mark_subtree_dirty(NodeId p_root, uint8_t p_flags) {
	const bool paint_self = (p_flags & DIRTY_PAINT) != 0;
	for (NodeId n = p_root; n != INVALID_NODE; n = next_in_tree_order(n, p_root)) {
		g_subtree_visits++;
		_set_dirty(n, p_flags | ((p_flags & DIRTY_STYLE) ? DIRTY_CHILD_STYLE : 0) | ((p_flags & DIRTY_LAYOUT) ? DIRTY_LAYOUT_SELF : 0), paint_self);
	}
}

// A child came or went at the end of the list: the element before it, which a selector sees as the neighbour (:last-child, +), restyles. The
// nodes between it and the change (text, parts of a control) restyle too, to be safe about which of them a selector counts.
void Dom::_mark_last_element_style_dirty(NodeId p_prev) {
	for (NodeId n = p_prev; n != INVALID_NODE; n = nodes[n].prev_sibling) {
		_set_dirty(n, DIRTY_STYLE);
		nodes[n].style_structural = true;
		if (nodes[n].type == NODE_ELEMENT && !nodes[n].internal) {
			break;
		}
	}
}

// A structural change can alter :first-child, :nth-child(), + and ~ for every sibling, so they all restyle.
void Dom::_mark_siblings_style_dirty(NodeId p_parent, NodeId p_except) {
	for (NodeId c = nodes[p_parent].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
		if (c != p_except) {
			_set_dirty(c, DIRTY_STYLE);
			nodes[c].style_structural = true;
		}
	}
	_set_dirty(p_parent, DIRTY_CHILD_STYLE);
}

// What the style sheets read of a sibling like this one (SiblingReads), by its tag, its classes and its id.
const SiblingReads &Dom::_reads() const {
	static const SiblingReads everything;
	return sibling_reads.is_made() ? *sibling_reads.get() : everything;
}

uint8_t Dom::_sibling_reads_of(const Node &p_node) const {
	const SiblingReads &r = _reads();
	uint8_t bits = r.unkeyed;
	if (bits == SiblingReads::ALL) {
		return bits;
	}
	if (!r.tags.is_empty()) {
		if (const uint8_t *b = r.tags.getptr(p_node.tag)) {
			bits |= *b;
		}
	}
	if (!r.ids.is_empty() && p_node.id != StringName()) {
		if (const uint8_t *b = r.ids.getptr(r.quirks ? StringName(String(p_node.id).to_lower()) : p_node.id)) {
			bits |= *b;
		}
	}
	if (!r.classes.is_empty()) {
		for (const StringName &c : p_node.classes) {
			if (const uint8_t *b = r.classes.getptr(r.quirks ? StringName(String(c).to_lower()) : c)) {
				bits |= *b;
			}
		}
	}
	return bits;
}

// An element came into the list of children of p_parent, or went out of it, between p_prev and p_next (the siblings it has now, or had).
// Marks what a selector can see that from, as the sheets say (SiblingReads): the element next to the change for :first-child and +, the
// one before it when it was the last for :last-child, the ones after it for :nth-child() and ~, the parent for :empty. What counts from the
// end (:nth-last-child()) is the style engine's: it restyles every child of a parent whose list changed. A part of a control (Node::internal)
// restyles with every change.
void Dom::_mark_siblings_for_change(NodeId p_parent, NodeId p_prev, NodeId p_next) {
	_set_dirty(p_parent, DIRTY_CHILD_STYLE);
	for (NodeId c = nodes[p_parent].last_child; c != INVALID_NODE && nodes[c].internal; c = nodes[c].prev_sibling) {
		_set_dirty(c, DIRTY_STYLE);
		nodes[c].style_structural = true;
	}
	const uint8_t any = _reads().any;
	if (any == 0) {
		return;
	}
	if (any & SiblingReads::COUNT) {
		for (NodeId c = nodes[p_parent].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
			if (nodes[c].type == NODE_ELEMENT && !nodes[c].internal && (_sibling_reads_of(nodes[c]) & SiblingReads::COUNT)) {
				_set_dirty(c, DIRTY_STYLE);
				nodes[c].style_structural = true;
			}
		}
	}
	if ((any & SiblingReads::EMPTY) && (_sibling_reads_of(nodes[p_parent]) & SiblingReads::EMPTY)) {
		_set_dirty(p_parent, DIRTY_STYLE);
		nodes[p_parent].style_structural = true;
	}
	NodeId next_element = INVALID_NODE;
	for (NodeId c = p_next; c != INVALID_NODE; c = nodes[c].next_sibling) {
		if (nodes[c].type == NODE_ELEMENT && !nodes[c].internal) {
			next_element = c;
			break;
		}
	}
	if (next_element == INVALID_NODE) {
		if (any & SiblingReads::PREVIOUS) {
			for (NodeId c = p_prev; c != INVALID_NODE; c = nodes[c].prev_sibling) {
				if (nodes[c].type == NODE_ELEMENT && !nodes[c].internal) {
					if (_sibling_reads_of(nodes[c]) & SiblingReads::PREVIOUS) {
						_set_dirty(c, DIRTY_STYLE);
						nodes[c].style_structural = true;
					}
					break;
				}
			}
		}
		return;
	}
	const bool later = (any & SiblingReads::LATER) != 0;
	if (!later && !(any & SiblingReads::NEXT)) {
		return;
	}
	for (NodeId c = next_element; c != INVALID_NODE; c = nodes[c].next_sibling) {
		if (nodes[c].type != NODE_ELEMENT || nodes[c].internal) {
			continue;
		}
		const uint8_t bits = _sibling_reads_of(nodes[c]);
		if (bits & (c == next_element ? (SiblingReads::NEXT | SiblingReads::LATER) : SiblingReads::LATER)) {
			_set_dirty(c, DIRTY_STYLE);
			nodes[c].style_structural = true;
		}
		if (!later) {
			break; // only the neighbour reads it
		}
	}
}

void Dom::mark_all_dirty(uint8_t p_flags) {
	const uint8_t extra = ((p_flags & DIRTY_STYLE) ? DIRTY_CHILD_STYLE : 0) | ((p_flags & DIRTY_LAYOUT) ? DIRTY_LAYOUT_SELF : 0);
	const bool paint_self = (p_flags & DIRTY_PAINT) != 0;
	for (uint32_t i = 0; i < nodes.size(); i++) {
		if (nodes[i].type != NODE_FREE) {
			_set_dirty(i, p_flags | extra, paint_self);
		}
	}
}

void Dom::compact_dirty_nodes() {
	dirty_epoch++; // (whoever compacts has cleared bits: what the climbs recorded no longer says what the ancestors carry)
	uint32_t kept = 0;
	for (uint32_t i = 0; i < dirty_nodes.size(); i++) {
		const NodeId id = dirty_nodes[i];
		Node &n = nodes[id];
		if (n.type == NODE_FREE || !n.dirty) {
			n.in_dirty_list = false;
			n.dirty_paint_self = false;
			n.paint_moved_only = false;
			continue;
		}
		if (!(n.dirty & DIRTY_PAINT)) {
			n.dirty_paint_self = false;
			n.paint_moved_only = false;
		}
		dirty_nodes[kept++] = id;
	}
	dirty_nodes.resize(kept);
}

bool Dom::dirty_list_complete() const {
	for (uint32_t i = 0; i < nodes.size(); i++) {
		if (nodes[i].dirty && !nodes[i].in_dirty_list) {
			return false;
		}
	}
	return true;
}

// ---- Nodes ----

NodeId Dom::_alloc_node(NodeType p_type) {
	NodeId id = 0;
	if (!free_list.is_empty()) {
		id = free_list[free_list.size() - 1];
		free_list.resize(free_list.size() - 1);
	} else {
		id = nodes.size();
		nodes.push_back(Node());
	}
	const uint32_t generation = nodes[id].generation;
	const bool listed = nodes[id].in_dirty_list; // the slot's old entry in the dirty list is still there
	nodes[id] = Node();
	if (!display_cache.is_empty()) {
		display_cache.erase(id); // (destroy_subtree() erases it as well; this is for a slot a clear() left)
	}
	nodes[id].generation = generation;
	nodes[id].in_dirty_list = listed;
	nodes[id].type = p_type;
	_set_dirty(id, DIRTY_ALL_OWN, true);
	_bump_unlogged(false); // (not in the tree yet: insert_before() says whether it matters)
	return id;
}

NodeId Dom::get_document_element() const {
	for (NodeId c = nodes[0].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
		if (nodes[c].type == NODE_ELEMENT) {
			return c;
		}
	}
	return INVALID_NODE;
}

NodeId Dom::get_head() const {
	const NodeId html = get_document_element();
	if (html == INVALID_NODE) {
		return INVALID_NODE;
	}
	for (NodeId c = nodes[html].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
		if (nodes[c].type == NODE_ELEMENT && nodes[c].tag == SNAME("head")) {
			return c;
		}
	}
	return INVALID_NODE;
}

NodeId Dom::get_body() const {
	const NodeId html = get_document_element();
	if (html == INVALID_NODE) {
		return INVALID_NODE;
	}
	for (NodeId c = nodes[html].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
		if (nodes[c].type == NODE_ELEMENT && nodes[c].tag == SNAME("body")) {
			return c;
		}
	}
	return INVALID_NODE;
}

int32_t Dom::get_depth(NodeId p_node) const {
	int32_t d = 0;
	for (NodeId n = p_node; n != INVALID_NODE && n < nodes.size() && nodes[n].type != NODE_DOCUMENT; n = nodes[n].parent) {
		d++;
	}
	return d;
}

int32_t Dom::get_subtree_height(NodeId p_node) const {
	// Iterative: the subtree may be as deep as the caller made it.
	int32_t best = 0, depth = 0;
	NodeId n = p_node;
	while (n != INVALID_NODE) {
		depth++;
		best = MAX(best, depth);
		if (nodes[n].first_child != INVALID_NODE) {
			n = nodes[n].first_child;
			continue;
		}
		while (n != INVALID_NODE && n != p_node && nodes[n].next_sibling == INVALID_NODE) {
			n = nodes[n].parent;
			depth--;
		}
		if (n == INVALID_NODE || n == p_node) {
			break;
		}
		n = nodes[n].next_sibling;
	}
	return best;
}

bool html_ui_tag_paints_specially(const StringName &p_tag) {
	static const StringName special[] = { "input", "select", "textarea", "progress", "meter", "details", "summary", "video", "audio", "canvas", "iframe", "object", "embed", "svg", "img", "picture", "dialog", "marquee", "label" };
	for (const StringName &t : special) {
		if (p_tag == t) {
			return true;
		}
	}
	return false;
}

NodeId Dom::create_element(const StringName &p_tag) {
	// Copied before _alloc_node(): the argument may be another node's (a template being cloned), and the node array can grow.
	const StringName lowered = _lower_name(p_tag);
	const NodeId id = _alloc_node(NODE_ELEMENT);
	nodes[id].tag = lowered;
	nodes[id].special_paint = html_ui_tag_paints_specially(lowered);
	static const StringName prompt_tag("godot-input");
	if (nodes[id].tag == prompt_tag) {
		input_prompt_seen = true;
	}
	if (nodes[id].tag == SNAME("bdi")) {
		dir_auto_possible = true;
	}
	if (!form_part_seen) {
		static const StringName input_tag("input"), textarea_tag("textarea"), select_tag("select"), progress_tag("progress"), meter_tag("meter"), form_tag("form");
		const StringName &tag = nodes[id].tag;
		form_part_seen = tag == input_tag || tag == textarea_tag || tag == select_tag || tag == progress_tag || tag == meter_tag || tag == form_tag;
	}
	if (!text_control_seen) {
		static const StringName input_tag("input"), textarea_tag("textarea"), select_tag("select");
		const StringName &tag = nodes[id].tag;
		text_control_seen = tag == input_tag || tag == textarea_tag || tag == select_tag;
	}
	{
		static const StringName slot_tag("godot-slot"), video_tag("video"), iframe_tag("iframe"), lottie_tag("lottie");
		const StringName &tag = nodes[id].tag;
		if (tag == slot_tag || tag == video_tag || tag == iframe_tag || tag == lottie_tag) {
			media_slot_seen = true;
			nodes[id].media_candidate = true;
		}
		if (tag == video_tag) {
			video_nodes.insert(id);
		}
	}
	return id;
}

NodeId Dom::clone_subtree(NodeId p_source, LocalVector<NodeId> &r_pairs) {
	ERR_FAIL_COND_V(!is_alive(p_source), INVALID_NODE);
	static const StringName src_name("src");
	NodeId root = INVALID_NODE;
	LocalVector<NodeId> sources;
	LocalVector<NodeId> parents;
	sources.push_back(p_source);
	parents.push_back(INVALID_NODE);
	while (!sources.is_empty()) {
		const NodeId source = sources[sources.size() - 1];
		const NodeId parent = parents[parents.size() - 1];
		sources.resize(sources.size() - 1);
		parents.resize(parents.size() - 1);
		if (is_full()) {
			continue;
		}
		const NodeType type = nodes[source].type;
		NodeId copy = INVALID_NODE;
		if (type == NODE_TEXT) {
			const String text = nodes[source].text; // (before the arena can grow)
			copy = create_text(text);
			set_span(copy, get_span(source));
			nodes[copy].from_markup = nodes[source].from_markup;
			nodes[copy].inert = nodes[source].inert;
		} else if (type == NODE_ELEMENT) {
			const StringName tag = nodes[source].tag;
			copy = create_element(tag);
			const Node &from = nodes[source];
			Node &to = nodes[copy];
			to.attributes = from.attributes;
			to.id = from.id;
			to.classes = from.classes;
			to.inert = from.inert;
			to.mod_box = from.mod_box;
			for (Attribute &a : to.attributes) {
				if (a.name == src_name) {
					_note_src(copy, a.value);
				}
			}
			copy_attribute_value_spans(source, copy); // (not the whole attribute's: set_attribute() leaves it unset, it is the text of the template's own start tag)
			r_pairs.push_back(source);
			r_pairs.push_back(copy);
		} else {
			continue; // Comments are not copied.
		}
		if (parent == INVALID_NODE) {
			root = copy;
		} else {
			_link(parent, copy, INVALID_NODE);
		}
		if (type == NODE_ELEMENT) {
			// The children go on the stack last first, so they come off in order.
			NodeId last = nodes[source].last_child;
			for (NodeId c = last; c != INVALID_NODE; c = nodes[c].prev_sibling) {
				sources.push_back(c);
				parents.push_back(copy);
			}
		}
	}
	return root;
}

NodeId Dom::create_text(const String &p_text) {
	const String text = p_text; // Before _alloc_node(), as in create_element(): p_text may be another node's.
	const NodeId id = _alloc_node(NODE_TEXT);
	nodes[id].text = text;
	return id;
}

NodeId Dom::create_comment(const String &p_text) {
	const String text = p_text; // Before _alloc_node(), as in create_element(): p_text may be another node's.
	const NodeId id = _alloc_node(NODE_COMMENT);
	nodes[id].text = text;
	return id;
}

NodeId Dom::create_internal(NodeId p_host, const StringName &p_tag) {
	ERR_FAIL_COND_V(!is_alive(p_host) || nodes[p_host].type != NODE_ELEMENT, INVALID_NODE);
	const NodeId id = create_element(p_tag);
	nodes[id].internal = true;
	append_child(p_host, id);
	return id;
}

NodeId Dom::first_internal_child(NodeId p_node) const {
	NodeId first = INVALID_NODE;
	for (NodeId c = nodes[p_node].last_child; c != INVALID_NODE && nodes[c].internal; c = nodes[c].prev_sibling) {
		first = c;
	}
	return first;
}

// ---- Tree mutation ----

bool Dom::_can_insert(NodeId p_parent, NodeId p_child) const {
	ERR_FAIL_COND_V_MSG(!is_alive(p_parent), false, "Dom: the parent node is not alive.");
	ERR_FAIL_COND_V_MSG(!is_alive(p_child), false, "Dom: the child node is not alive.");
	ERR_FAIL_COND_V_MSG(nodes[p_parent].type != NODE_ELEMENT && nodes[p_parent].type != NODE_DOCUMENT, false, "Dom: only elements and the document take children.");
	ERR_FAIL_COND_V_MSG(nodes[p_child].type == NODE_DOCUMENT, false, "Dom: the document cannot be a child.");
	ERR_FAIL_COND_V_MSG(is_inclusive_ancestor(p_child, p_parent), false, "Dom: a node cannot be inserted into itself or its descendants.");
	if (max_depth != INT32_MAX) {
		ERR_FAIL_COND_V_MSG((int64_t)get_depth(p_parent) + get_subtree_height(p_child) > max_depth, false, vformat("Dom: nesting would pass the limit of %d levels (html_ui/limits/max_dom_depth).", max_depth));
	}
	return true;
}

// Links an already detached child before p_reference (INVALID_NODE = at the end), without marking anything.
void Dom::_link(NodeId p_parent, NodeId p_child, NodeId p_reference) {
	Node &parent = nodes[p_parent];
	Node &child = nodes[p_child];
	child.parent = p_parent;
	child.climb_epoch = 0; // (what is above it is another path now)
	if (p_reference == INVALID_NODE) {
		child.prev_sibling = parent.last_child;
		child.next_sibling = INVALID_NODE;
		if (parent.last_child != INVALID_NODE) {
			nodes[parent.last_child].next_sibling = p_child;
		} else {
			parent.first_child = p_child;
		}
		parent.last_child = p_child;
	} else {
		Node &ref = nodes[p_reference];
		child.next_sibling = p_reference;
		child.prev_sibling = ref.prev_sibling;
		if (ref.prev_sibling != INVALID_NODE) {
			nodes[ref.prev_sibling].next_sibling = p_child;
		} else {
			parent.first_child = p_child;
		}
		ref.prev_sibling = p_child;
	}
}

void Dom::_unlink(NodeId p_child) {
	Node &child = nodes[p_child];
	if (child.parent == INVALID_NODE) {
		return;
	}
	Node &parent = nodes[child.parent];
	if (child.prev_sibling != INVALID_NODE) {
		nodes[child.prev_sibling].next_sibling = child.next_sibling;
	} else {
		parent.first_child = child.next_sibling;
	}
	if (child.next_sibling != INVALID_NODE) {
		nodes[child.next_sibling].prev_sibling = child.prev_sibling;
	} else {
		parent.last_child = child.prev_sibling;
	}
	child.parent = INVALID_NODE;
	child.prev_sibling = INVALID_NODE;
	child.next_sibling = INVALID_NODE;
	if (!top_layer.is_empty()) {
		_top_layer_prune(p_child);
	}
}

void Dom::append_child(NodeId p_parent, NodeId p_child) {
	insert_before(p_parent, p_child, INVALID_NODE);
}

void Dom::insert_before(NodeId p_parent, NodeId p_child, NodeId p_reference) {
	if (!_can_insert(p_parent, p_child)) {
		return;
	}
	if (p_reference != INVALID_NODE) {
		ERR_FAIL_COND_MSG(!is_alive(p_reference) || nodes[p_reference].parent != p_parent, "Dom: the reference node is not a child of the parent.");
		if (p_reference == p_child) {
			p_reference = nodes[p_child].next_sibling;
		}
	}
	if (nodes[p_child].parent != INVALID_NODE) {
		remove_child(p_child);
	}
	if (p_reference == INVALID_NODE && !nodes[p_child].internal) {
		// The parts of a control stay after the children the script adds.
		p_reference = first_internal_child(p_parent);
	}

	const bool appended = p_reference == INVALID_NODE;
	const NodeId prev = nodes[p_parent].last_child;
	_link(p_parent, p_child, p_reference);

	// The inserted subtree has no valid style (and may carry the old one from another position): all of it restyles.
	_mark_subtree_dirty(p_child, DIRTY_ALL_OWN);
	nodes[p_child].style_structural = true;
	if (nodes[p_child].internal) {
		if (appended) {
			_mark_last_element_style_dirty(prev);
			_set_dirty(p_parent, DIRTY_CHILD_STYLE);
		} else {
			_mark_siblings_style_dirty(p_parent, p_child);
		}
	} else {
		_mark_siblings_for_change(p_parent, nodes[p_child].prev_sibling, nodes[p_child].next_sibling);
	}
	_set_dirty(p_parent, DIRTY_CHILDREN_CHANGED);
	_mark_child_list_dirty(p_parent);
	if (track_tree_changes) {
		_log_invalidation(p_parent, INVALIDATE_TREE, StringName());
	}
	_invalidate_dir_auto_from(p_parent);
	if (!id_index_dirty && is_inclusive_ancestor(0, p_parent)) {
		_id_index_add_subtree(p_child);
	}
	_registry_subtree_changed(p_child, p_parent);
	_bump_unlogged(_structure_matters_to_forms(p_child, p_parent));
}

// Whether putting p_subtree under p_parent, or taking it from there, can change what a form control is or does: it holds a control, a form,
// or a part of one (a fieldset, a datalist, a legend, an option), or it goes in or out of a control that is made of its children (a select's
// options, a textarea's text, a progress bar). A page that never made a control has nothing to change.
bool Dom::_structure_matters_to_forms(NodeId p_subtree, NodeId p_parent) const {
	if (!form_part_seen) {
		return false;
	}
	static const StringName t_input("input"), t_textarea("textarea"), t_select("select"), t_progress("progress"), t_meter("meter"), t_form("form"),
			t_fieldset("fieldset"), t_datalist("datalist"), t_legend("legend"), t_option("option"), t_optgroup("optgroup");
	for (NodeId a = p_parent; a != INVALID_NODE; a = nodes[a].parent) {
		const StringName &tag = nodes[a].tag;
		if (tag == t_select || tag == t_datalist || tag == t_option || tag == t_optgroup || tag == t_progress || tag == t_meter || tag == t_textarea || tag == t_input) {
			return true;
		}
	}
	for (NodeId n = p_subtree; n != INVALID_NODE; n = next_in_tree_order(n, p_subtree)) {
		if (nodes[n].type != NODE_ELEMENT) {
			continue;
		}
		const StringName &tag = nodes[n].tag;
		if (tag == t_input || tag == t_textarea || tag == t_select || tag == t_progress || tag == t_meter || tag == t_form || tag == t_fieldset || tag == t_datalist || tag == t_legend || tag == t_option || tag == t_optgroup) {
			return true;
		}
	}
	return false;
}

void Dom::remove_child(NodeId p_child) {
	ERR_FAIL_COND_MSG(!is_alive(p_child), "Dom: the node is not alive.");
	const NodeId parent = nodes[p_child].parent;
	if (parent == INVALID_NODE) {
		return;
	}
	const bool was_last = nodes[p_child].next_sibling == INVALID_NODE;
	const bool forms_matter = _structure_matters_to_forms(p_child, parent);
	const NodeId prev = nodes[p_child].prev_sibling;
	const NodeId next = nodes[p_child].next_sibling;
	if (!id_index_dirty && is_inclusive_ancestor(0, parent)) {
		_id_index_remove_subtree(p_child);
	}
	_registry_subtree_changed(p_child, parent);
	_unlink(p_child);

	if (!nodes[p_child].internal) {
		_mark_siblings_for_change(parent, prev, next);
	} else if (was_last) {
		_mark_last_element_style_dirty(prev);
		_set_dirty(parent, DIRTY_CHILD_STYLE);
	} else {
		_mark_siblings_style_dirty(parent, INVALID_NODE);
	}
	_set_dirty(parent, DIRTY_CHILDREN_CHANGED);
	_mark_child_list_dirty(parent);
	if (track_tree_changes) {
		_log_invalidation(parent, INVALIDATE_TREE, StringName());
	}
	_invalidate_dir_auto_from(parent);
	_bump_unlogged(forms_matter);
}

void Dom::destroy_subtree(NodeId p_node) {
	ERR_FAIL_COND_MSG(!is_alive(p_node), "Dom: the node is not alive.");
	ERR_FAIL_COND_MSG(p_node == 0, "Dom: the document node cannot be destroyed.");
	remove_child(p_node);

	LocalVector<NodeId> doomed;
	for (NodeId n = p_node; n != INVALID_NODE; n = next_in_tree_order(n, p_node)) {
		doomed.push_back(n);
	}
	// Reverse, so the free list hands out the subtree's first node last (cheap locality, no semantic meaning).
	for (uint32_t i = doomed.size(); i > 0; i--) {
		const NodeId n = doomed[i - 1];
		implicit_anchors.erase(n);
		if (nodes[n].style_index >= 0) {
			released_styles.push_back(nodes[n].style_index);
		}
		if (nodes[n].type == NODE_ELEMENT) {
			destroyed_elements.push_back(n);
			if (nodes[n].media_candidate) {
				video_nodes.erase(n);
			}
		}
		const uint32_t generation = nodes[n].generation + 1;
		const bool listed = nodes[n].in_dirty_list;
		if (n < source_slot.size() && source_slot[n] != 0) {
			_source_erase(n, nodes[n].type);
		}
		nodes[n] = Node();
		if (!display_cache.is_empty()) {
			display_cache.erase(n);
		}
		nodes[n].generation = generation;
		nodes[n].in_dirty_list = listed;
		free_list.push_back(n);
	}
	_bump_unlogged(false); // (remove_child() took the subtree's ids out of the index, and said whether a control went with it)
}

// ---- Where nodes came from in the parsed text (task 769) ----

// The place in source_pool of a node's record, or UINT32_MAX when it has none and p_make is false. A made record has p_attributes entries
// for attributes when the node is an element (all of them invalid).
uint32_t Dom::_source_record(NodeId p_node, bool p_make, int32_t p_attributes) {
	if (p_node < source_slot.size() && source_slot[p_node] != 0) {
		return source_slot[p_node] - 1;
	}
	if (!p_make) {
		return UINT32_MAX;
	}
	if (p_node >= source_slot.size()) {
		source_slot.resize_initialized(p_node + 1);
	}
	const bool element = nodes[p_node].type == NODE_ELEMENT;
	if (source_garbage > 4096 && source_garbage * 2 > source_pool.size()) {
		_source_compact();
	}
	const uint32_t at = source_pool.size();
	const uint32_t size = _source_size(element, element ? p_attributes : 0);
	source_pool.resize(at + size);
	for (uint32_t i = 0; i < size; i++) {
		source_pool[at + i] = -1;
	}
	if (element) {
		source_pool[at + 3] = p_attributes;
	}
	source_slot[p_node] = at + 1;
	return at;
}

void Dom::_source_erase(NodeId p_node, NodeType p_type) {
	if (p_node >= source_slot.size() || source_slot[p_node] == 0) {
		return;
	}
	const uint32_t at = source_slot[p_node] - 1;
	source_slot[p_node] = 0;
	source_garbage += _source_size(p_type == NODE_ELEMENT, p_type == NODE_ELEMENT ? source_pool[at + 3] : 0);
	if (p_node + 1 == source_slot.size()) {
		// The last slot: the table need not reach it.
		uint32_t keep = source_slot.size() - 1;
		while (keep > 0 && source_slot[keep - 1] == 0) {
			keep--;
		}
		source_slot.resize(keep);
	}
	if (source_slot.is_empty()) {
		source_pool.clear();
		source_garbage = 0;
	}
}

// Writes the records again one after another, in the order of the nodes, leaving out the holes.
void Dom::_source_compact() {
	LocalVector<int32_t> pool;
	pool.reserve(source_pool.size() - MIN(source_garbage, (uint32_t)source_pool.size()));
	for (uint32_t id = 0; id < source_slot.size(); id++) {
		if (source_slot[id] == 0) {
			continue;
		}
		const uint32_t at = source_slot[id] - 1;
		const bool element = id < nodes.size() && nodes[id].type == NODE_ELEMENT;
		const uint32_t size = _source_size(element, element ? source_pool[at + 3] : 0);
		source_slot[id] = pool.size() + 1;
		for (uint32_t i = 0; i < size; i++) {
			pool.push_back(source_pool[at + i]);
		}
	}
	source_pool = std::move(pool);
	source_garbage = 0;
	LocalVector<uint32_t> slots; // exactly as big as it needs to be: the vector's own growth leaves up to half of it empty
	slots.reserve(source_slot.size());
	for (uint32_t i = 0; i < source_slot.size(); i++) {
		slots.push_back(source_slot[i]);
	}
	source_slot = std::move(slots);
}

// The record of an element: begin, end, the end of the start tag (which begins where the element does), the number of attributes, and 4 for
// each. A node that is not an element has the first two.
SourceSpan Dom::get_span(NodeId p_node) const {
	SourceSpan span;
	if (p_node < source_slot.size() && source_slot[p_node] != 0) {
		const int32_t begin = source_pool[source_slot[p_node] - 1];
		const int32_t end = source_pool[source_slot[p_node]];
		if (begin >= 0 && end >= 0) {
			span.begin = begin;
			span.end = end;
		}
	}
	return span;
}

SourceSpan Dom::get_start_tag_span(NodeId p_node) const {
	SourceSpan span;
	if (p_node < source_slot.size() && source_slot[p_node] != 0 && p_node < nodes.size() && nodes[p_node].type == NODE_ELEMENT) {
		const int32_t begin = source_pool[source_slot[p_node] - 1];
		const int32_t end = source_pool[source_slot[p_node] + 1];
		if (begin >= 0 && end >= 0) {
			span.begin = begin;
			span.end = end;
		}
	}
	return span;
}

SourceSpan Dom::get_attribute_span(NodeId p_node, uint32_t p_index) const {
	SourceSpan span;
	if (p_node < source_slot.size() && source_slot[p_node] != 0 && p_node < nodes.size() && nodes[p_node].type == NODE_ELEMENT) {
		const uint32_t at = source_slot[p_node] - 1;
		if (p_index < (uint32_t)source_pool[at + 3]) {
			span.begin = source_pool[at + 4 + 4 * p_index];
			span.end = source_pool[at + 5 + 4 * p_index];
		}
	}
	return span;
}

SourceSpan Dom::get_attribute_value_span(NodeId p_node, uint32_t p_index) const {
	SourceSpan span;
	if (p_node < source_slot.size() && source_slot[p_node] != 0 && p_node < nodes.size() && nodes[p_node].type == NODE_ELEMENT) {
		const uint32_t at = source_slot[p_node] - 1;
		if (p_index < (uint32_t)source_pool[at + 3]) {
			span.begin = source_pool[at + 6 + 4 * p_index];
			span.end = source_pool[at + 7 + 4 * p_index];
		}
	}
	return span;
}

// Drops the spans of attribute p_index (it was removed): the ones after it move up.
void Dom::_source_remove_attribute(NodeId p_node, uint32_t p_index) {
	const uint32_t at = _source_record(p_node, false, 0);
	if (at == UINT32_MAX || nodes[p_node].type != NODE_ELEMENT || p_index >= (uint32_t)source_pool[at + 3]) {
		return;
	}
	const uint32_t count = source_pool[at + 3];
	for (uint32_t i = p_index + 1; i < count; i++) {
		for (uint32_t k = 0; k < 4; k++) {
			source_pool[at + 4 + 4 * (i - 1) + k] = source_pool[at + 4 + 4 * i + k];
		}
	}
	source_pool[at + 3] = count - 1;
	source_garbage += 4;
}

void Dom::set_span(NodeId p_node, SourceSpan p_span) {
	ERR_FAIL_COND(!is_alive(p_node));
	nodes[p_node].from_markup = p_span.is_valid();
	if (!keep_source_spans) {
		return;
	}
	const bool element = nodes[p_node].type == NODE_ELEMENT;
	const uint32_t at = _source_record(p_node, p_span.is_valid(), 0);
	if (at == UINT32_MAX) {
		return;
	}
	if (!p_span.is_valid()) {
		source_pool[at + 1] = -1;
		if (!element || source_pool[at + 2] < 0) {
			source_pool[at] = -1; // (an element's start tag begins where it does: the begin stays while there is a start tag)
		}
		return;
	}
	ERR_FAIL_COND_MSG(element && source_pool[at + 2] >= 0 && source_pool[at] != p_span.begin, "Dom: an element's span begins where its start tag does.");
	source_pool[at] = p_span.begin;
	source_pool[at + 1] = p_span.end;
}

void Dom::set_start_tag_span(NodeId p_node, SourceSpan p_span) {
	ERR_FAIL_COND(!is_alive(p_node));
	ERR_FAIL_COND(nodes[p_node].type != NODE_ELEMENT);
	if (!keep_source_spans) {
		return;
	}
	const uint32_t at = _source_record(p_node, p_span.is_valid(), 0);
	if (at == UINT32_MAX) {
		return;
	}
	if (!p_span.is_valid()) {
		source_pool[at + 2] = -1;
		if (source_pool[at + 1] < 0) {
			source_pool[at] = -1;
		}
		return;
	}
	ERR_FAIL_COND_MSG(source_pool[at + 1] >= 0 && source_pool[at] != p_span.begin, "Dom: an element's start tag begins where the element does.");
	source_pool[at] = p_span.begin;
	source_pool[at + 2] = p_span.end;
}

void Dom::reserve_attribute_spans(NodeId p_node, uint32_t p_count) {
	ERR_FAIL_COND(!is_alive(p_node));
	ERR_FAIL_COND(nodes[p_node].type != NODE_ELEMENT);
	if (p_count == 0 || !keep_source_spans) {
		return;
	}
	const uint32_t at = _source_record(p_node, true, p_count);
	const uint32_t have = source_pool[at + 3];
	if (have >= p_count) {
		return;
	}
	// Bigger: a new record, with the old one's entries.
	const uint32_t was = source_slot[p_node] - 1;
	const uint32_t was_size = _source_size(true, have);
	if (was + was_size == source_pool.size()) {
		// The last record: grown where it is.
		source_pool.resize(was + _source_size(true, p_count));
		for (uint32_t i = was_size; i < _source_size(true, p_count); i++) {
			source_pool[was + i] = -1;
		}
		source_pool[was + 3] = p_count;
		return;
	}
	LocalVector<int32_t> old; // (a compaction in the call below would move it)
	for (uint32_t i = 0; i < was_size; i++) {
		old.push_back(source_pool[was + i]);
	}
	source_garbage += was_size;
	source_slot[p_node] = 0;
	const uint32_t made = _source_record(p_node, true, p_count);
	for (uint32_t i = 0; i < was_size; i++) {
		source_pool[made + i] = old[i];
	}
	source_pool[made + 3] = p_count;
}

void Dom::set_attribute_spans(NodeId p_node, uint32_t p_index, SourceSpan p_span, SourceSpan p_value_span) {
	ERR_FAIL_COND(!is_alive(p_node));
	ERR_FAIL_COND(nodes[p_node].type != NODE_ELEMENT);
	if (!keep_source_spans) {
		return;
	}
	const bool any = p_span.is_valid() || p_value_span.is_valid();
	uint32_t at = _source_record(p_node, false, 0);
	if (at == UINT32_MAX || (uint32_t)source_pool[at + 3] <= p_index) {
		if (!any) {
			return;
		}
		reserve_attribute_spans(p_node, p_index + 1);
		at = source_slot[p_node] - 1;
	}
	source_pool[at + 4 + 4 * p_index] = p_span.begin;
	source_pool[at + 5 + 4 * p_index] = p_span.end;
	source_pool[at + 6 + 4 * p_index] = p_value_span.begin;
	source_pool[at + 7 + 4 * p_index] = p_value_span.end;
}

void Dom::copy_attribute_value_spans(NodeId p_from, NodeId p_to) {
	ERR_FAIL_COND(!is_alive(p_from) || !is_alive(p_to));
	if (p_from >= source_slot.size() || source_slot[p_from] == 0 || nodes[p_from].type != NODE_ELEMENT || nodes[p_to].type != NODE_ELEMENT) {
		return;
	}
	const uint32_t count = MIN((uint32_t)source_pool[source_slot[p_from] + 2], nodes[p_to].attributes.size());
	for (uint32_t i = 0; i < count; i++) {
		const SourceSpan value = get_attribute_value_span(p_from, i);
		if (value.is_valid()) {
			set_attribute_spans(p_to, i, SourceSpan(), value);
		}
	}
}

// ---- Attributes ----

static thread_local uint64_t g_class_splits = 0;

uint64_t Dom::get_class_split_count() {
	return g_class_splits;
}

static void _split_classes(const String &p_value, LocalVector<StringName> &r_classes) {
	g_class_splits++;
	r_classes.clear();
	const char32_t *s = p_value.get_data();
	const int length = p_value.length();
	int i = 0;
	while (i < length) {
		while (i < length && _is_ascii_ws(s[i])) {
			i++;
		}
		const int begin = i;
		while (i < length && !_is_ascii_ws(s[i])) {
			i++;
		}
		if (i > begin) {
			r_classes.push_back(StringName(String::utf32(Span(s + begin, i - begin))));
		}
	}
}

void Dom::_note_attribute_name(const StringName &p_name) {
	const char32_t *name = p_name.get_data(); // (no String is made of it: this runs for every attribute a page is loaded with)
	if (name[0] == 'o' && name[1] == 'n' && name[2] == ':' && !on_attributes.has(p_name)) {
		on_attributes.insert(p_name);
	}
}

void Dom::_note_src(NodeId p_node, const String &p_value) {
	if (p_value.containsn(".json") || p_value.containsn(".lottie")) {
		media_slot_seen = true; // an <img> that names an animation is played (MediaHost::wants_sync)
		static const StringName img_tag("img");
		Node &node = nodes[p_node];
		if (!node.media_candidate && node.tag == img_tag) {
			node.media_candidate = true;
			if (is_inclusive_ancestor(0, p_node)) {
				registry_dirty[REGISTRY_MEDIA_SLOT] = true;
			}
		}
	}
}

void Dom::refresh_attribute_caches(NodeId p_node) {
	ERR_FAIL_COND(!is_alive(p_node));
	Node &n = nodes[p_node];
	static const StringName id_name("id");
	static const StringName class_name("class");
	static const StringName dir_name("dir");
	static const StringName src_name("src");
	const StringName old_id = n.id;
	n.id = StringName();
	n.classes.clear();
	for (const Attribute &a : n.attributes) {
		if (a.name == id_name) {
			n.id = a.value.is_empty() ? StringName() : StringName(a.value);
		} else if (a.name == class_name) {
			_split_classes(a.value, n.classes);
		} else if (a.name == dir_name && a.value.strip_edges().to_lower() == "auto") {
			dir_auto_possible = true;
		} else if (a.name == src_name) {
			_note_src(p_node, a.value);
		} else {
			_note_attribute_name(a.name);
		}
	}
	if (!id_index_dirty && old_id != n.id && is_inclusive_ancestor(0, p_node)) {
		if (!old_id.is_empty()) {
			_id_index_remove(p_node, old_id);
		}
		_id_index_add(p_node);
	}
}

const String *Dom::get_attribute(NodeId p_node, const StringName &p_name) const {
	ERR_FAIL_COND_V(!is_alive(p_node), nullptr);
	const StringName name = _lower_name(p_name);
	if (nodes[p_node].style_text_lazy && name == SNAME("style")) {
		materialize_style_text(p_node);
	}
	for (const Attribute &a : nodes[p_node].attributes) {
		if (a.name == name) {
			return &a.value;
		}
	}
	return nullptr;
}

uint64_t Dom::get_name_normalisation_count() {
	return g_name_normalisations;
}

const String *Dom::get_attribute_lowered(NodeId p_node, const StringName &p_name) const {
	ERR_FAIL_COND_V(!is_alive(p_node), nullptr);
	if (nodes[p_node].style_text_lazy && p_name == SNAME("style")) {
		materialize_style_text(p_node);
	}
	for (const Attribute &a : nodes[p_node].attributes) {
		if (a.name == p_name) {
			return &a.value;
		}
	}
	return nullptr;
}

const String *Dom::get_attribute(NodeId p_node, const AttrName &p_name) const {
	ERR_FAIL_COND_V(!is_alive(p_node), nullptr);
	if (nodes[p_node].style_text_lazy && p_name == SNAME("style")) {
		materialize_style_text(p_node);
	}
	for (const Attribute &a : nodes[p_node].attributes) {
		if (a.name == p_name) {
			return &a.value;
		}
	}
	return nullptr;
}

bool Dom::has_attribute(NodeId p_node, const StringName &p_name) const {
	return get_attribute(p_node, p_name) != nullptr;
}

Dom::~Dom() {
	if (style_text_provider) {
		style_text_provider->dom_gone(this);
	}
}

void Dom::materialize_style_text(NodeId p_node) const {
	if (!is_alive(p_node) || !nodes[p_node].style_text_lazy) {
		return;
	}
	Node &n = const_cast<Node &>(nodes[p_node]);
	n.style_text_lazy = false; // (before the text is asked for: the engine reads the attribute through the accessors above)
	static const StringName style_name("style");
	const String text = style_text_provider ? style_text_provider->style_text_for(p_node) : String();
	for (uint32_t i = 0; i < n.attributes.size(); i++) {
		if (n.attributes[i].name == style_name) {
			n.attributes[i].value = text;
			const_cast<Dom *>(this)->set_attribute_spans(p_node, i, SourceSpan(), SourceSpan());
			break;
		}
	}
}

// What set_attribute("style", text) does besides storing the text, for a write that left the text unmade: the attribute must exist already.
void Dom::note_style_text_written(NodeId p_node) {
	ERR_FAIL_COND(!is_alive(p_node));
	static const StringName style_name("style");
	nodes[p_node].style_text_lazy = true;
	_log_invalidation(p_node, INVALIDATE_ATTRIBUTE, style_name);
	_mark_dirty_up(p_node, DIRTY_STYLE);
	_bump_touched(p_node, style_name);
}

void Dom::set_attribute(NodeId p_node, const StringName &p_name, const String &p_value) {
	ERR_FAIL_COND(!is_alive(p_node));
	ERR_FAIL_COND_MSG(nodes[p_node].type != NODE_ELEMENT, "Dom: attributes belong to elements.");
	const StringName name = _lower_name(p_name);
	static const StringName id_name("id");
	static const StringName class_name("class");
	if (name == SNAME("style")) {
		css_work_add(g_css_work.style_attribute_sets);
	}

	Node &n = nodes[p_node];
	bool found = false;
	StringName old_id = n.id;
	LocalVector<StringName> old_classes;
	if (name == class_name) {
		old_classes = n.classes;
	}
	// The text a typed write left unmade is replaced by this one: whatever it says now, the write is a change.
	const bool replaces_lazy = n.style_text_lazy && name == SNAME("style");
	n.style_text_lazy = n.style_text_lazy && !replaces_lazy;
	for (uint32_t i = 0; i < n.attributes.size(); i++) {
		Attribute &a = n.attributes[i];
		if (a.name == name) {
			found = true;
			if (a.value == p_value && !replaces_lazy) {
				return;
			}
			a.value = p_value;
			// The text it was parsed from no longer says this.
			set_attribute_spans(p_node, i, SourceSpan(), SourceSpan());
			break;
		}
	}
	if (!found) {
		Attribute a;
		a.name = name;
		a.value = p_value;
		n.attributes.push_back(a);
	}
	if (name == id_name) {
		n.id = p_value.is_empty() ? StringName() : StringName(p_value);
		if (!id_index_dirty && old_id != n.id && is_inclusive_ancestor(0, p_node)) {
			if (!old_id.is_empty()) {
				_id_index_remove(p_node, old_id);
			}
			_id_index_add(p_node);
		}
		_log_invalidation(p_node, INVALIDATE_ID, old_id);
		_log_invalidation(p_node, INVALIDATE_ID, n.id);
	} else if (name == class_name) {
		_split_classes(p_value, n.classes);
		_log_class_difference(p_node, old_classes, n.classes);
	} else {
		_log_invalidation(p_node, INVALIDATE_ATTRIBUTE, name);
		if (name == SNAME("dir") && p_value.strip_edges().to_lower() == "auto") {
			dir_auto_possible = true;
		} else if (name == SNAME("src")) {
			_note_src(p_node, p_value);
		} else {
			_note_attribute_name(name);
		}
	}
	if (attribute_read_by_selectors_only(name)) {
		_mark_style_maybe(p_node);
	} else {
		_mark_dirty_up(p_node, _attribute_affects_only_style(name) ? (uint8_t)DIRTY_STYLE : DIRTY_ALL_OWN);
	}
	if (localizer && _attribute_affects_localization(name)) {
		localization_generation++;
		_mark_subtree_dirty(p_node, DIRTY_LAYOUT | DIRTY_PAINT);
	}
	_bump_touched(p_node, name);
}

void Dom::remove_attribute(NodeId p_node, const StringName &p_name) {
	ERR_FAIL_COND(!is_alive(p_node));
	const StringName name = _lower_name(p_name);
	static const StringName id_name("id");
	static const StringName class_name("class");

	Node &n = nodes[p_node];
	if (name == SNAME("style")) {
		n.style_text_lazy = false;
	}
	for (uint32_t i = 0; i < n.attributes.size(); i++) {
		if (n.attributes[i].name == name) {
			n.attributes.remove_at(i);
			_source_remove_attribute(p_node, i);
			if (name == id_name) {
				_log_invalidation(p_node, INVALIDATE_ID, n.id);
				if (!id_index_dirty && !n.id.is_empty() && is_inclusive_ancestor(0, p_node)) {
					_id_index_remove(p_node, n.id);
				}
				n.id = StringName();
			} else if (name == class_name) {
				LocalVector<StringName> none;
				_log_class_difference(p_node, n.classes, none);
				n.classes.clear();
			} else {
				_log_invalidation(p_node, INVALIDATE_ATTRIBUTE, name);
			}
			if (attribute_read_by_selectors_only(name)) {
				_mark_style_maybe(p_node);
			} else {
				_mark_dirty_up(p_node, _attribute_affects_only_style(name) ? (uint8_t)DIRTY_STYLE : DIRTY_ALL_OWN);
			}
			if (localizer && _attribute_affects_localization(name)) {
				localization_generation++;
				_mark_subtree_dirty(p_node, DIRTY_LAYOUT | DIRTY_PAINT);
			}
			_bump_touched(p_node, name);
			return;
		}
	}
}

bool Dom::has_class(NodeId p_node, const StringName &p_class) const {
	ERR_FAIL_COND_V(!is_alive(p_node), false);
	for (const StringName &c : nodes[p_node].classes) {
		if (c == p_class) {
			return true;
		}
	}
	return false;
}

// ---- Text ----

void Dom::set_text(NodeId p_node, const String &p_text) {
	ERR_FAIL_COND(!is_alive(p_node));
	ERR_FAIL_COND_MSG(nodes[p_node].type != NODE_TEXT && nodes[p_node].type != NODE_COMMENT, "Dom: set_text() is for text and comment nodes.");
	if (nodes[p_node].text == p_text) {
		return;
	}
	const bool was_empty = nodes[p_node].text.is_empty();
	nodes[p_node].text = p_text;
	set_span(p_node, SourceSpan());
	_mark_dirty_up(p_node, DIRTY_LAYOUT | DIRTY_PAINT);
	if (nodes[p_node].type == NODE_TEXT && nodes[p_node].parent != INVALID_NODE && was_empty != p_text.is_empty()) {
		// :empty
		_mark_dirty_up(nodes[p_node].parent, DIRTY_STYLE);
		nodes[nodes[p_node].parent].style_structural = true;
	}
	if (nodes[p_node].type == NODE_TEXT && nodes[p_node].parent != INVALID_NODE) {
		_invalidate_dir_auto_from(nodes[p_node].parent);
	}
	_bump_touched(p_node, StringName());
}

const String &Dom::get_display_text(NodeId p_text_node) const {
	const Node &n = nodes[p_text_node];
	if (!localizer || n.type != NODE_TEXT || n.text.is_empty()) {
		return n.text;
	}
	DisplayCache &c = display_cache[p_text_node];
	if (c.generation != localization_generation || c.source != n.text || (c.paragraph && c.version != version)) {
		c.generation = localization_generation;
		c.source = n.text;
		c.version = version;
		String out;
		bool paragraph = false;
		if (localizer->localize_text(*this, p_text_node, out, paragraph)) {
			c.text = out;
			c.paragraph = paragraph;
		} else {
			c.text = n.text;
			c.paragraph = paragraph; // (a text in a paragraph that has no translation is shown again when its paragraph gets one)
		}
	}
	return c.text;
}

String Dom::get_display_attribute(NodeId p_element, const StringName &p_name) const {
	const String *a = get_attribute(p_element, p_name);
	if (!a) {
		return String();
	}
	String out;
	if (localizer && !a->is_empty() && localizer->localize_attribute(*this, p_element, p_name, *a, out)) {
		return out;
	}
	return *a;
}

String Dom::get_display_text_content(NodeId p_node) const {
	ERR_FAIL_COND_V(!is_alive(p_node), String());
	if (nodes[p_node].type == NODE_TEXT) {
		return get_display_text(p_node);
	}
	String out;
	for (NodeId n = next_in_tree_order(p_node, p_node); n != INVALID_NODE; n = next_in_tree_order(n, p_node)) {
		if (nodes[n].type == NODE_TEXT) {
			out += get_display_text(n);
		}
	}
	return out;
}

String Dom::get_text_content(NodeId p_node) const {
	ERR_FAIL_COND_V(!is_alive(p_node), String());
	const Node &root = nodes[p_node];
	if (root.type == NODE_TEXT || root.type == NODE_COMMENT) {
		return root.text;
	}
	String out;
	for (NodeId n = next_in_tree_order(p_node, p_node); n != INVALID_NODE;) {
		if (nodes[n].internal) {
			n = next_skipping_children(n, p_node); // The parts of a control are not its text.
			continue;
		}
		if (nodes[n].type == NODE_TEXT) {
			out += nodes[n].text;
		}
		n = next_in_tree_order(n, p_node);
	}
	return out;
}

void Dom::set_text_content(NodeId p_node, const String &p_text) {
	ERR_FAIL_COND(!is_alive(p_node));
	const NodeType type = nodes[p_node].type;
	if (type == NODE_TEXT || type == NODE_COMMENT) {
		set_text(p_node, p_text);
		return;
	}
	ERR_FAIL_COND_MSG(type != NODE_ELEMENT && type != NODE_DOCUMENT, "Dom: textContent needs an element, text or comment.");
	while (public_first_child(p_node) != INVALID_NODE) {
		destroy_subtree(public_first_child(p_node));
	}
	if (!p_text.is_empty() && !is_full()) { // max_dom_nodes: text that would not fit is left out
		append_child(p_node, create_text(p_text));
	}
}

void Dom::_sibling_cache_validate() const {
	// Positions read the structure and the tags only, so a change of state (:hover and the like) leaves them alone.
	if (sibling_cache_version != content_version || sibling_cache_position.size() != nodes.size()) {
		sibling_cache_version = content_version;
		sibling_cache_position.resize(nodes.size());
		sibling_cache_total.resize(nodes.size());
		type_cache_position.resize(nodes.size());
		type_cache_total.resize(nodes.size());
		for (uint32_t i = 0; i < nodes.size(); i++) {
			sibling_cache_position[i] = 0;
			sibling_cache_total[i] = 0;
			type_cache_position[i] = 0;
			type_cache_total[i] = 0;
		}
	}
}

void Dom::get_element_sibling_position(NodeId p_node, int32_t &r_from_start, int32_t &r_from_end) const {
	const NodeId parent = nodes[p_node].parent;
	if (parent == INVALID_NODE) {
		r_from_start = r_from_end = 1;
		return;
	}
	_sibling_cache_validate();
	if (sibling_cache_position[p_node] == 0) {
		int32_t count = 0;
		for (NodeId c = nodes[parent].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
			sibling_scan_steps++;
			if (nodes[c].type == NODE_ELEMENT) {
				sibling_cache_position[c] = ++count;
			}
		}
		for (NodeId c = nodes[parent].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
			if (nodes[c].type == NODE_ELEMENT) {
				sibling_cache_total[c] = count;
			}
		}
	}
	r_from_start = sibling_cache_position[p_node];
	r_from_end = sibling_cache_total[p_node] - r_from_start + 1;
}

bool Dom::get_element_type_position(NodeId p_node, int32_t &r_from_start, int32_t &r_from_end) const {
	const Node &node = nodes[p_node];
	if (node.type != NODE_ELEMENT || node.internal) {
		return false;
	}
	const NodeId parent = node.parent;
	if (parent == INVALID_NODE) {
		r_from_start = r_from_end = 1;
		return true;
	}
	_sibling_cache_validate();
	if (type_cache_position[p_node] == 0) {
		// One walk of the parent's children gives every one of them its place among those of its tag.
		HashMap<StringName, int32_t> counts;
		for (NodeId c = nodes[parent].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
			sibling_scan_steps++;
			if (nodes[c].type == NODE_ELEMENT && !nodes[c].internal) {
				type_cache_position[c] = ++counts[nodes[c].tag];
			}
		}
		for (NodeId c = nodes[parent].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
			if (nodes[c].type == NODE_ELEMENT && !nodes[c].internal) {
				type_cache_total[c] = counts[nodes[c].tag];
			}
		}
	}
	r_from_start = type_cache_position[p_node];
	r_from_end = type_cache_total[p_node] - r_from_start + 1;
	return true;
}

void Dom::set_state(NodeId p_node, uint32_t p_state_bits, bool p_on) {
	ERR_FAIL_COND(!is_alive(p_node));
	Node &n = nodes[p_node];
	const uint32_t next = p_on ? (n.state | p_state_bits) : (n.state & ~p_state_bits);
	if (next == n.state) {
		return;
	}
	_log_invalidation(p_node, INVALIDATE_STATE, StringName(), n.state ^ next);
	n.state = next;
	// Selectors read state; whether it changes a box or only paint is for the style engine to say after it recomputes.
	_mark_style_maybe(p_node);
	version++; // not content_version: only what a selector reads changed
	note_touched(p_node, StringName());
}

void Dom::set_view_transition(bool p_active, const Vector<String> &p_types) {
	bool types_changed = view_transition_types.size() != p_types.size();
	for (int i = 0; !types_changed && i < p_types.size(); i++) {
		types_changed = view_transition_types[i] != p_types[i];
	}
	view_transition_types = p_types;
	const NodeId root = get_document_element();
	if (root == INVALID_NODE) {
		return;
	}
	set_state(root, STATE_VT_ACTIVE, p_active);
	if (types_changed) {
		set_state(root, STATE_VT_TYPES, !(nodes[root].state & STATE_VT_TYPES));
	}
}

// ---- Queries and traversal ----

uint8_t Dom::_registry_bits(NodeId p_node) const {
	static const StringName prompt_tag("godot-input");
	const Node &node = nodes[p_node];
	if (node.type != NODE_ELEMENT) {
		return 0;
	}
	return (node.media_candidate ? 1 << REGISTRY_MEDIA_SLOT : 0) | (node.tag == prompt_tag ? 1 << REGISTRY_PROMPT : 0);
}

// A subtree is about to come into the document or go out of it (or has just come in): when an element of a kind the registries hold is
// in it, the registry of the kind is rebuilt by the next question.
void Dom::_registry_subtree_changed(NodeId p_root, NodeId p_parent) {
	if (!media_slot_seen && !input_prompt_seen) {
		return; // most pages: nothing to find
	}
	if (registry_dirty[0] && registry_dirty[1]) {
		return;
	}
	if (!is_inclusive_ancestor(0, p_parent)) {
		return; // a subtree that is not in the document is not in the registries
	}
	uint8_t bits = 0;
	for (NodeId n = p_root; n != INVALID_NODE && bits != 3; n = next_in_tree_order(n, p_root)) {
		page_walk_steps++;
		bits |= _registry_bits(n);
	}
	for (int k = 0; k < 2; k++) {
		if (bits & (1 << k)) {
			registry_dirty[k] = true;
		}
	}
}

const LocalVector<NodeId> &Dom::get_registry(RegistryKind p_kind) const {
	if (registry_dirty[p_kind]) {
		registries[0].clear();
		registries[1].clear();
		for (NodeId n = next_in_tree_order(0, 0); n != INVALID_NODE; n = next_in_tree_order(n, 0)) {
			page_walk_steps++;
			const uint8_t bits = _registry_bits(n);
			if (bits & (1 << REGISTRY_MEDIA_SLOT)) {
				registries[REGISTRY_MEDIA_SLOT].push_back(n);
			}
			if (bits & (1 << REGISTRY_PROMPT)) {
				registries[REGISTRY_PROMPT].push_back(n);
			}
		}
		registry_dirty[0] = registry_dirty[1] = false;
	}
	return registries[p_kind];
}

void Dom::get_video_nodes(LocalVector<NodeId> &r_nodes) const {
	r_nodes.clear();
	for (const NodeId &n : video_nodes) {
		r_nodes.push_back(n);
	}
	r_nodes.sort();
}

void Dom::_id_index_add(NodeId p_node, bool p_in_tree_order) const {
	const Node &node = nodes[p_node];
	if (node.type != NODE_ELEMENT || node.id.is_empty()) {
		return;
	}
	IdEntry &entry = id_index[node.id];
	entry.nodes.push_back(p_node);
	if (entry.nodes.size() == 1) {
		entry.first = p_node;
	} else if (!p_in_tree_order) {
		entry.first = INVALID_NODE; // it may come before the one that was first: the next question finds out
	}
}

void Dom::_id_index_remove(NodeId p_node, const StringName &p_id) const {
	HashMap<StringName, IdEntry>::Iterator it = id_index.find(p_id);
	if (!it) {
		return;
	}
	LocalVector<NodeId> &list = it->value.nodes;
	for (uint32_t i = 0; i < list.size(); i++) {
		if (list[i] == p_node) {
			list.remove_at_unordered(i);
			break;
		}
	}
	if (list.is_empty()) {
		id_index.remove(it);
	} else if (list.size() == 1) {
		it->value.first = list[0];
	} else if (it->value.first == p_node) {
		it->value.first = INVALID_NODE;
	}
}

void Dom::_id_index_add_subtree(NodeId p_root) const {
	for (NodeId n = p_root; n != INVALID_NODE; n = next_in_tree_order(n, p_root)) {
		id_index_walk_steps++;
		_id_index_add(n);
	}
}

void Dom::_id_index_remove_subtree(NodeId p_root) const {
	for (NodeId n = p_root; n != INVALID_NODE; n = next_in_tree_order(n, p_root)) {
		id_index_walk_steps++;
		if (nodes[n].type == NODE_ELEMENT && !nodes[n].id.is_empty()) {
			_id_index_remove(n, nodes[n].id);
		}
	}
}

NodeId Dom::_first_element_by_id(const StringName &p_id) const {
	if (p_id.is_empty()) {
		return INVALID_NODE;
	}
	if (id_index_dirty) {
		id_index.clear();
		for (NodeId n = 0; n != INVALID_NODE; n = next_in_tree_order(n, 0)) {
			id_index_walk_steps++;
			_id_index_add(n, true);
		}
		id_index_dirty = false;
	}
	HashMap<StringName, IdEntry>::Iterator it = id_index.find(p_id);
	if (!it) {
		return INVALID_NODE;
	}
	if (it->value.first == INVALID_NODE) {
		// Several elements have the id, and the set changed since the last question: the first in tree order, by one walk.
		for (NodeId n = 0; n != INVALID_NODE; n = next_in_tree_order(n, 0)) {
			id_index_walk_steps++;
			if (nodes[n].type == NODE_ELEMENT && nodes[n].id == p_id) {
				it->value.first = n;
				break;
			}
		}
	}
	return it->value.first;
}

// The first element in tree order with the id that a mod wrote (p_inert) or the game did, else p_else. Only reached when the first
// element with the id is of the other kind, so a page without mods costs one test of a flag.
NodeId Dom::_element_by_id_of(const StringName &p_id, bool p_inert, NodeId p_else) const {
	HashMap<StringName, IdEntry>::Iterator it = id_index.find(p_id);
	if (it && it->value.nodes.size() > 1) {
		for (NodeId n = 0; n != INVALID_NODE; n = next_in_tree_order(n, 0)) {
			if (nodes[n].type == NODE_ELEMENT && nodes[n].id == p_id && nodes[n].inert == p_inert) {
				return n;
			}
		}
	}
	return p_else;
}

NodeId Dom::get_element_by_id(const StringName &p_id) const {
	const NodeId n = _first_element_by_id(p_id);
	return n == INVALID_NODE || !nodes[n].inert ? n : _element_by_id_of(p_id, false, n);
}

NodeId Dom::get_game_element_by_id(const StringName &p_id) const {
	const NodeId n = _first_element_by_id(p_id);
	return n == INVALID_NODE || !nodes[n].inert ? n : _element_by_id_of(p_id, false, INVALID_NODE);
}

NodeId Dom::get_referenced_element(NodeId p_from, const StringName &p_id) const {
	if (p_from == INVALID_NODE || !nodes[p_from].inert) {
		return get_game_element_by_id(p_id);
	}
	const NodeId n = _first_element_by_id(p_id);
	return n == INVALID_NODE || nodes[n].inert ? n : _element_by_id_of(p_id, true, n);
}

NodeId Dom::next_in_tree_order(NodeId p_node, NodeId p_root) const {
	if (nodes[p_node].first_child != INVALID_NODE) {
		return nodes[p_node].first_child;
	}
	return next_skipping_children(p_node, p_root);
}

NodeId Dom::next_skipping_children(NodeId p_node, NodeId p_root) const {
	NodeId n = p_node;
	while (n != p_root && n != INVALID_NODE) {
		if (nodes[n].next_sibling != INVALID_NODE) {
			return nodes[n].next_sibling;
		}
		n = nodes[n].parent;
	}
	return INVALID_NODE;
}

bool Dom::is_inclusive_ancestor(NodeId p_ancestor, NodeId p_node) const {
	for (NodeId n = p_node; n != INVALID_NODE; n = nodes[n].parent) {
		if (n == p_ancestor) {
			return true;
		}
	}
	return false;
}

// ---- Serialisation: WHATWG HTML "serializing HTML fragments" (13.3), scripting disabled ----

static bool _is_void_element(const StringName &p_tag) {
	static const char *const void_tags[] = { "area", "base", "basefont", "bgsound", "br", "col", "embed", "frame", "hr", "img", "input", "keygen", "link", "meta", "param", "source", "track", "wbr" };
	for (const char *t : void_tags) {
		if (p_tag == t) {
			return true;
		}
	}
	return false;
}

// Text children of these are written as they are.
static bool _is_raw_text_parent(const StringName &p_tag) {
	static const char *const raw_tags[] = { "style", "script", "xmp", "iframe", "noembed", "noframes", "plaintext" };
	for (const char *t : raw_tags) {
		if (p_tag == t) {
			return true;
		}
	}
	return false;
}

static void _escape_into(String &r_out, const String &p_text, bool p_attribute) {
	const char32_t *s = p_text.get_data();
	const int length = p_text.length();
	int run = 0; // Start of the pending run of characters that need no escape.
	for (int i = 0; i < length; i++) {
		const char *replacement = nullptr;
		switch (s[i]) {
			case '&':
				replacement = "&amp;";
				break;
			case 0xA0:
				replacement = "&nbsp;";
				break;
			case '<':
				replacement = "&lt;";
				break;
			case '>':
				replacement = "&gt;";
				break;
			case '"':
				if (p_attribute) {
					replacement = "&quot;";
				}
				break;
			default:
				break;
		}
		if (replacement) {
			if (i > run) {
				r_out += String::utf32(Span(s + run, i - run));
			}
			r_out += replacement;
			run = i + 1;
		}
	}
	if (length > run) {
		r_out += String::utf32(Span(s + run, length - run));
	}
}

static void _serialize_open(const Dom &p_dom, NodeId p_id, String &r_out, bool &r_descend) {
	const Node &n = p_dom.get(p_id);
	r_descend = false;
	switch (n.type) {
		case NODE_ELEMENT: {
			p_dom.materialize_style_text(p_id);
			r_out += "<";
			r_out += n.tag;
			for (const Attribute &a : n.attributes) {
				r_out += " ";
				r_out += a.name;
				r_out += "=\"";
				_escape_into(r_out, a.value, true);
				r_out += "\"";
			}
			r_out += ">";
			r_descend = !_is_void_element(n.tag);
		} break;
		case NODE_TEXT: {
			const bool raw = n.parent != INVALID_NODE && p_dom.get(n.parent).type == NODE_ELEMENT && _is_raw_text_parent(p_dom.get(n.parent).tag);
			if (raw) {
				r_out += n.text;
			} else {
				_escape_into(r_out, n.text, false);
			}
		} break;
		case NODE_COMMENT: {
			r_out += "<!--";
			r_out += n.text;
			r_out += "-->";
		} break;
		case NODE_DOCUMENT: {
			r_descend = true;
		} break;
		default:
			break;
	}
}

static void _serialize_close(const Dom &p_dom, NodeId p_id, String &r_out) {
	const Node &n = p_dom.get(p_id);
	if (n.type == NODE_ELEMENT) {
		r_out += "</";
		r_out += n.tag;
		r_out += ">";
	}
}

// Iterative so a deeply nested document cannot overflow the stack.
static String _serialize(const Dom &p_dom, NodeId p_root, bool p_include_root) {
	String out;
	NodeId cur = p_include_root ? p_root : p_dom.public_first_child(p_root);
	if (cur == INVALID_NODE) {
		return out;
	}
	while (true) {
		bool descend = false;
		_serialize_open(p_dom, cur, out, descend);
		if (descend && p_dom.public_first_child(cur) != INVALID_NODE) {
			cur = p_dom.public_first_child(cur);
			continue;
		}
		if (descend && !(p_include_root && cur == p_root && p_dom.get(cur).type == NODE_DOCUMENT)) {
			_serialize_close(p_dom, cur, out);
		}
		// Next sibling, or up and close.
		while (true) {
			if (p_include_root && cur == p_root) {
				return out;
			}
			const NodeId next = p_dom.public_next_sibling(cur);
			if (next != INVALID_NODE) {
				cur = next;
				break;
			}
			cur = p_dom.get(cur).parent;
			if (!p_include_root && cur == p_root) {
				return out;
			}
			_serialize_close(p_dom, cur, out);
		}
	}
}

String Dom::serialize_children(NodeId p_node) const {
	ERR_FAIL_COND_V(!is_alive(p_node), String());
	return _serialize(*this, p_node, false);
}

String Dom::serialize(NodeId p_node) const {
	ERR_FAIL_COND_V(!is_alive(p_node), String());
	if (nodes[p_node].type == NODE_DOCUMENT) {
		return _serialize(*this, p_node, false);
	}
	return _serialize(*this, p_node, true);
}

} // namespace HtmlUI
