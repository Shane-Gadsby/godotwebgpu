/**************************************************************************/
/*  html_dom.h                                                            */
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

#pragma once

#include "core/string/string_name.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

// The DOM of one HtmlView: a dense arena of nodes addressed by 32-bit index plus a generation counter.
// There is no Object per element; scripts see HtmlElement handles (view/html_element.h) that name (index, generation).
// Contract file: changing a declaration here needs the lead's agreement (modules/html_ui/DESIGN.md).

namespace HtmlUI {

typedef uint32_t NodeId;
static constexpr NodeId INVALID_NODE = UINT32_MAX;

// Range [begin, end) in the source text a node or attribute came from, counted in code points of the Godot String that was
// parsed (UTF-32 characters, not UTF-8 bytes); begin == end == -1 when created by script or implied by the parser.
struct SourceSpan {
	int32_t begin = -1;
	int32_t end = -1;
	bool is_valid() const { return begin >= 0; }
};

enum NodeType : uint8_t {
	NODE_FREE, // Slot on the free list.
	NODE_DOCUMENT, // Always node 0.
	NODE_ELEMENT,
	NODE_TEXT,
	NODE_COMMENT,
};

// Dirty bits, set by mutation, cleared by the stage that consumes them.
enum DirtyFlags : uint8_t {
	DIRTY_STYLE = 1 << 0, // This node's own style must be recomputed.
	DIRTY_CHILD_STYLE = 1 << 1, // Some descendant has DIRTY_STYLE.
	DIRTY_LAYOUT = 1 << 2, // Box tree or geometry under this node must be rebuilt.
	DIRTY_PAINT = 1 << 3,
	// Perf additions. The four above say "somewhere at or under this node"; these say what is wrong at the node itself.
	DIRTY_LAYOUT_SELF = 1 << 4, // The node's own box or content changed (set together with DIRTY_LAYOUT, by Dom::mark_dirty); only LayoutEngine clears it.
	DIRTY_SUBTREE_STYLE = 1 << 5, // Every descendant must recompute its style (a class or state a selector reads from an ancestor changed).
	DIRTY_CHILDREN_CHANGED = 1 << 6, // The child list changed (insert, remove, :empty): siblings that structural selectors read restyle.
};

// Element state the selector engine reads (:hover, :focus, ...). Kept as bits so invalidation can diff them.
enum ElementState : uint16_t {
	STATE_HOVER = 1 << 0,
	STATE_ACTIVE = 1 << 1,
	STATE_FOCUS = 1 << 2,
	STATE_FOCUS_VISIBLE = 1 << 3,
	STATE_FOCUS_WITHIN = 1 << 4,
	STATE_CHECKED = 1 << 5,
	STATE_DISABLED = 1 << 6,
	STATE_TARGET = 1 << 7,
	STATE_GAMEPAD = 1 << 8, // :-godot-gamepad, focus moved by gamepad navigation.
	STATE_OPEN = 1 << 9, // :open, a select's picker is showing.
	STATE_INVALID = 1 << 10, // :invalid (the constraint validation said so); :valid is its absence on a control that is a candidate.
	STATE_USER_INVALID = 1 << 11, // :user-invalid, :invalid after the user interacted.
	STATE_OUT_OF_RANGE = 1 << 12,
	STATE_INDETERMINATE = 1 << 13,
	STATE_SELECTED = 1 << 14, // :-godot-selected
	STATE_USER_VALID = 1 << 15,
};

// What a mutation changed about an element, for the style engine's selector invalidation (see Dom::get_style_invalidations()).
enum InvalidationKind : uint8_t {
	INVALIDATE_CLASS, // name = the class that was added or removed
	INVALIDATE_ID, // name = the old or the new id
	INVALIDATE_ATTRIBUTE, // name = the attribute (not class/id)
	INVALIDATE_STATE, // state_bits = the ElementState bits that flipped
};

struct StyleInvalidation {
	NodeId node = INVALID_NODE;
	InvalidationKind kind = INVALIDATE_CLASS;
	uint16_t state_bits = 0;
	StringName name;
};

struct Attribute {
	StringName name; // Lower-case for HTML elements.
	String value;
	SourceSpan span; // The whole `name="value"` text.
	SourceSpan value_span; // The value only, without quotes.
};

struct Node {
	NodeType type = NODE_FREE;
	uint8_t dirty = 0;
	uint16_t state = 0;
	// A part of a form control that the user agent made (the thumb of a range, the picker of a select): a real element so the
	// cascade, layout, hit testing and transitions treat it like any other, but not part of the document the script sees. It
	// is a child of its control, after the control's own children; children, innerHTML, textContent and the structural
	// selectors all skip it. Its tag is the reserved name of the part (`-godot-pe-slider-thumb`), which is what the
	// pseudo-element selectors (`input::-webkit-slider-thumb`) match.
	bool internal = false;
	uint32_t generation = 0;

	NodeId parent = INVALID_NODE;
	NodeId first_child = INVALID_NODE;
	NodeId last_child = INVALID_NODE;
	NodeId prev_sibling = INVALID_NODE;
	NodeId next_sibling = INVALID_NODE;

	// Elements.
	StringName tag; // Lower-case local name ("div", "inventory-slot").
	StringName id; // Cached from the id attribute.
	LocalVector<StringName> classes; // Cached from the class attribute.
	LocalVector<Attribute> attributes;
	SourceSpan span; // Start tag through end tag (or the text / comment).
	SourceSpan start_tag_span;

	// Text and comments.
	String text;

	// Per-node slot for the style engine (index into StyleEngine's computed style storage) and for script data.
	int32_t style_index = -1;
	uint64_t user_data = 0;
};

class Dom {
	LocalVector<Node> nodes;
	LocalVector<NodeId> free_list;
	HashMap<StringName, NodeId> id_index; // First element with each id, in tree order at the time of the last rebuild.
	bool id_index_dirty = true;
	uint64_t version = 0; // Bumped by every mutation.
	LocalVector<StyleInvalidation> style_invalidations;
	bool invalidations_overflowed = false;
	void _log_class_difference(NodeId p_node, const LocalVector<StringName> &p_before, const LocalVector<StringName> &p_after);
	void _log_invalidation(NodeId p_node, InvalidationKind p_kind, const StringName &p_name, uint16_t p_state_bits = 0);

	void _mark_dirty_up(NodeId p_node, uint8_t p_flags);
	void _mark_subtree_dirty(NodeId p_root, uint8_t p_flags);
	void _mark_siblings_style_dirty(NodeId p_parent, NodeId p_except);
	NodeId _alloc_node(NodeType p_type);
	void _unlink(NodeId p_child);
	void _link(NodeId p_parent, NodeId p_child, NodeId p_reference);
	bool _can_insert(NodeId p_parent, NodeId p_child) const;

public:
	// Node 0 is the document. After parsing, the document's element child is <html>, with <head> and <body>.
	Dom();

	void clear();
	uint64_t get_version() const { return version; }

	_FORCE_INLINE_ uint32_t size() const { return nodes.size(); }
	_FORCE_INLINE_ bool is_alive(NodeId p_node) const { return p_node < nodes.size() && nodes[p_node].type != NODE_FREE; }
	_FORCE_INLINE_ bool is_alive(NodeId p_node, uint32_t p_generation) const { return is_alive(p_node) && nodes[p_node].generation == p_generation; }
	_FORCE_INLINE_ const Node &get(NodeId p_node) const { return nodes[p_node]; }
	_FORCE_INLINE_ Node &get_mut(NodeId p_node) { return nodes[p_node]; }

	NodeId get_document() const { return 0; }
	NodeId get_document_element() const; // <html>
	NodeId get_head() const;
	NodeId get_body() const;

	NodeId create_element(const StringName &p_tag);
	NodeId create_text(const String &p_text);
	NodeId create_comment(const String &p_text);
	// Makes a part of p_host (see Node::internal) and appends it after the host's children.
	NodeId create_internal(NodeId p_host, const StringName &p_tag);
	// The children of p_node the script can see: the chain stops at the first internal part.
	_FORCE_INLINE_ NodeId public_first_child(NodeId p_node) const {
		const NodeId c = nodes[p_node].first_child;
		return c != INVALID_NODE && nodes[c].internal ? INVALID_NODE : c;
	}
	_FORCE_INLINE_ NodeId public_next_sibling(NodeId p_node) const {
		const NodeId c = nodes[p_node].next_sibling;
		return c != INVALID_NODE && nodes[c].internal ? INVALID_NODE : c;
	}
	// The first internal part of p_node, or INVALID_NODE.
	NodeId first_internal_child(NodeId p_node) const;

	// Tree mutation. Each marks the affected nodes dirty and bumps the version.
	void append_child(NodeId p_parent, NodeId p_child);
	void insert_before(NodeId p_parent, NodeId p_child, NodeId p_reference); // p_reference INVALID_NODE = append.
	void remove_child(NodeId p_child); // Detaches; the subtree stays alive until destroy_subtree().
	void destroy_subtree(NodeId p_node); // Detaches if attached and frees every node of the subtree (generation bump).

	// Attributes. Setting "id" or "class" refreshes the cached id/classes.
	const String *get_attribute(NodeId p_node, const StringName &p_name) const; // nullptr when absent.
	bool has_attribute(NodeId p_node, const StringName &p_name) const;
	void set_attribute(NodeId p_node, const StringName &p_name, const String &p_value);
	void remove_attribute(NodeId p_node, const StringName &p_name);
	bool has_class(NodeId p_node, const StringName &p_class) const;
	// Recomputes Node::id and Node::classes from the attributes. For code (the parser) that fills Node::attributes
	// directly; set_attribute()/remove_attribute() already keep them in step.
	void refresh_attribute_caches(NodeId p_node);

	void set_text(NodeId p_node, const String &p_text); // Text and comment nodes.
	String get_text_content(NodeId p_node) const; // Concatenated descendant text, like Node.textContent.
	void set_text_content(NodeId p_node, const String &p_text); // Replaces all children with one text node.

	void set_state(NodeId p_node, uint16_t p_state_bits, bool p_on); // Marks style dirty on change.

	NodeId get_element_by_id(const StringName &p_id);

	// Tree-order traversal helpers. p_root bounds the walk; INVALID_NODE when done.
	NodeId next_in_tree_order(NodeId p_node, NodeId p_root) const;
	NodeId next_skipping_children(NodeId p_node, NodeId p_root) const;
	bool is_inclusive_ancestor(NodeId p_ancestor, NodeId p_node) const;

	void mark_dirty(NodeId p_node, uint8_t p_flags) { _mark_dirty_up(p_node, p_flags); }
	// Class, id, attribute and state changes since the style engine last consumed them (StyleEngine::update() clears
	// them). The engine reads them to restyle only the descendants and siblings that a selector can see the change from.
	// When the log overflowed, entries were dropped: the consumer must treat every dirty node as changed in unknown ways.
	const LocalVector<StyleInvalidation> &get_style_invalidations() const { return style_invalidations; }
	bool style_invalidations_overflowed() const { return invalidations_overflowed; }
	void clear_style_invalidations() {
		style_invalidations.clear();
		invalidations_overflowed = false;
	}
	void mark_all_dirty(uint8_t p_flags);

	// Serialisation (innerHTML/outerHTML): HTML syntax, escaping per the HTML spec's serialisation algorithm.
	String serialize_children(NodeId p_node) const;
	String serialize(NodeId p_node) const;
};

} // namespace HtmlUI
