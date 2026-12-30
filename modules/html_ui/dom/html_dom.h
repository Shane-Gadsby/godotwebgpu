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
#include "core/templates/hash_set.h"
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
	// The node's child list changed and nothing else about its own box (set with DIRTY_LAYOUT, but not DIRTY_LAYOUT_SELF, by an insert or a
	// remove): the layout rebuilds the boxes of the children that came and goes, not the node's own. Cleared with DIRTY_LAYOUT_SELF.
	DIRTY_CHILD_LIST = 1 << 7,
};

// Element state the selector engine reads (:hover, :focus, ...). Kept as bits so invalidation can diff them.
enum ElementState : uint32_t {
	STATE_HOVER = 1 << 0,
	STATE_ACTIVE = 1 << 1,
	STATE_FOCUS = 1 << 2,
	STATE_FOCUS_VISIBLE = 1 << 3,
	STATE_FOCUS_WITHIN = 1 << 4,
	STATE_CHECKED = 1 << 5,
	STATE_DISABLED = 1 << 6,
	STATE_TARGET = 1 << 7,
	STATE_GAMEPAD = 1 << 8, // :-godot-gamepad, focus moved by gamepad navigation.
	STATE_INERT = 1 << 9, // :-godot-inert on the roots of subtrees a modal dialog or a screen stack made inert (the `inert` attribute is read from the DOM).
	STATE_MODAL = 1 << 10, // :modal, a dialog opened with showModal().
	STATE_HOLDING = 1 << 11, // :-godot-holding, a hold-to-confirm element whose hold is in progress.
	STATE_DEVICE_KEYBOARD = 1 << 12, // On the document element only: the input device last used (:-godot-device(keyboard)).
	STATE_DEVICE_GAMEPAD = 1 << 13,
	STATE_DEVICE_TOUCH = 1 << 14,
	STATE_DRAGGING = 1 << 15, // :-godot-dragging, the source element of a drag.
	STATE_DROP_TARGET = 1 << 16, // :-godot-drop-target, the element a dragover was accepted on.
	STATE_DRAG_IMAGE = 1 << 17, // :-godot-drag-image, only while the drag image is being captured.
	STATE_OPEN = 1 << 18, // :open, a select's picker is showing.
	STATE_INVALID = 1 << 19, // :invalid (the constraint validation said so); :valid is its absence on a control that is a candidate.
	STATE_USER_INVALID = 1 << 20, // :user-invalid, :invalid after the user interacted.
	STATE_OUT_OF_RANGE = 1 << 21,
	STATE_INDETERMINATE = 1 << 22,
	STATE_SELECTED = 1 << 23, // :-godot-selected
	STATE_USER_VALID = 1 << 24,
	STATE_TOP_LAYER = 1 << 25, // In the top layer (Dom::top_layer_add()): drawn above the page, its containing block is the viewport.
	STATE_POPOVER_OPEN = 1 << 26, // :popover-open, a popover that is showing.
	STATE_FAMILY_XBOX = 1 << 27, // On the document element only, with STATE_DEVICE_GAMEPAD: the pad in use is an Xbox one (:-godot-device(xbox)).
	STATE_FAMILY_PLAYSTATION = 1 << 28,
	STATE_FAMILY_SWITCH = 1 << 29,
	STATE_VT_ACTIVE = 1 << 30, // On the document element only: a view transition is active (:active-view-transition).
	STATE_VT_TYPES = 1u << 31, // On the document element only: flips whenever the active transition's types change, so :active-view-transition-type() restyles.
};

// What a mutation changed about an element, for the style engine's selector invalidation (see Dom::get_style_invalidations()).
enum InvalidationKind : uint8_t {
	INVALIDATE_CLASS, // name = the class that was added or removed
	INVALIDATE_ID, // name = the old or the new id
	INVALIDATE_ATTRIBUTE, // name = the attribute (not class/id)
	INVALIDATE_STATE, // state_bits = the ElementState bits that flipped
	INVALIDATE_TREE, // node = a parent whose child list changed (an insertion or a removal); logged only while Dom::set_track_tree_changes() is on
};

struct Touch {
	NodeId node = INVALID_NODE;
	StringName name;
};

struct StyleInvalidation {
	NodeId node = INVALID_NODE;
	InvalidationKind kind = INVALIDATE_CLASS;
	uint32_t state_bits = 0;
	StringName name;
};

// What the style sheets read of where an element stands among its siblings, so that a child put in or taken out of a list marks only the
// siblings a selector can see it from (Dom::set_sibling_reads(); the style engine makes it from its rules). The bits say which change
// to the list the element's style can depend on. Names are the subject of the compound that reads the position: an element is looked at
// if its id, a class or its tag is named, or if the read has no name (`unkeyed`).
struct SiblingReads {
	enum : uint8_t {
		NEXT = 1, // the element right after the one that came or went (:first-child, +)
		PREVIOUS = 2, // the element right before it, when it was the last one (:last-child, :only-child)
		LATER = 4, // every element after it (:nth-child(), :first-of-type, ~)
		EMPTY = 8, // the parent, when it gained its first child or lost its last (:empty)
		ALL = NEXT | PREVIOUS | LATER | EMPTY,
		COUNT = 16, // every element of the list (sibling-count()): not part of ALL, which the lookups take as "no need to look at the names"
	};
	uint8_t unkeyed = ALL; // what an element of any kind is read for (everything, until the style engine says otherwise)
	HashMap<StringName, uint8_t> tags;
	HashMap<StringName, uint8_t> classes; // lower case when quirks
	HashMap<StringName, uint8_t> ids; // lower case when quirks
	bool quirks = false;
	uint8_t any = ALL; // the union of every entry above
	const void *owner = nullptr; // whose it is (Dom::set_sibling_reads())
	uint64_t serial = 0; // which version of the owner's rules
};

// A value made on first use and copied deep: for tables a view with no rule that needs them should not pay for (an empty one costs its
// pointer). A copy of a made one is made too.
template <class T>
class LazyBox {
	T *ptr = nullptr;

public:
	LazyBox() = default;
	LazyBox(const LazyBox &p_other) {
		if (p_other.ptr) {
			ptr = memnew(T(*p_other.ptr));
		}
	}
	LazyBox(LazyBox &&p_other) noexcept :
			ptr(p_other.ptr) {
		p_other.ptr = nullptr;
	}
	LazyBox &operator=(const LazyBox &p_other) {
		if (this != &p_other) {
			T *copy = p_other.ptr ? memnew(T(*p_other.ptr)) : nullptr;
			if (ptr) {
				memdelete(ptr);
			}
			ptr = copy;
		}
		return *this;
	}
	LazyBox &operator=(LazyBox &&p_other) noexcept {
		if (this != &p_other) {
			if (ptr) {
				memdelete(ptr);
			}
			ptr = p_other.ptr;
			p_other.ptr = nullptr;
		}
		return *this;
	}
	~LazyBox() {
		if (ptr) {
			memdelete(ptr);
		}
	}
	T &make() { // the value, made now if there is none
		if (!ptr) {
			ptr = memnew(T);
		}
		return *ptr;
	}
	void reset() {
		if (ptr) {
			memdelete(ptr);
			ptr = nullptr;
		}
	}
	bool is_made() const { return ptr != nullptr; }
	const T *get() const { return ptr; }
	T *operator->() const { return ptr; }
	T &operator*() const { return *ptr; }
};

// The name an attribute is stored and looked up under: lower-case for HTML elements, except what follows `bind:class.`
// (`bind:class.isActive` names the class `isActive`, and class names are case-sensitive), and what follows `bind:style.--` (the name of a
// custom property, `bind:style.--MyColor`).
String normalize_attribute_name(const String &p_name);
// An attribute no style code reads, only selectors (title, tabindex, role, aria-*, data-* but the engine's own): see Dom::set_attribute().
bool attribute_read_by_selectors_only(const StringName &p_name);

struct Attribute {
	StringName name; // Lower-case for HTML elements (see normalize_attribute_name()).
	String value;
	// Where the attribute was in the parsed text is not here: Dom::get_attribute_span() and get_attribute_value_span() (task 769).
};

// The one property a script gave another value, when nothing else asks for the element's layout (Node::layout_one_value).
enum LayoutOneValue : uint8_t {
	LAYOUT_ONE_NONE,
	LAYOUT_ONE_WIDTH, // a bar
	LAYOUT_ONE_GROW, // `flex-grow`: a slider's value moves its thumb this way
};

struct Node {
	NodeType type = NODE_FREE;
	uint8_t dirty = 0;
	bool in_dirty_list = false; // Dom::dirty_nodes holds this node's slot (kept across a free: the slot's entry is still there); only Dom writes it
	bool dirty_paint_self = false; // This node's own paint changed (set only on the node marked DIRTY_PAINT, not propagated to ancestors).
	bool paint_moved_only = false; // dirty_paint_self is set because the node's transform (or what it is worked out with) changed, and for nothing else (Dom::mark_paint_moved()); the display list builder then moves the recorded layer instead of recording the element again
	// The `style` attribute's text is not made yet: a script's typed write (StyleEngine::set_inline_typed()) changed the declarations the style
	// engine holds for this element, and the attribute is written from them when something reads it (Dom::materialize_style_text()).
	bool style_text_lazy = false;
	bool style_inline_only = false; // DIRTY_STYLE is set because a script wrote properties StyleEngine can put into the style it has (StyleEngine::set_inline_property()), and for nothing else
	uint8_t layout_one_value = 0; // DIRTY_LAYOUT_SELF is set because a script wrote another value of this one property (LAYOUT_ONE_*, StyleEngine::update()), and for nothing else; 0: not so
	bool layout_containing_only = false; // the same, because it started or stopped being a containing block (a transform came or went)
	bool layout_geometry_only = false; // the same, because a size, margin, padding, border width, gap or flex factor changed and nothing the boxes are made from (task 696): the layout keeps the element's boxes
	// DIRTY_STYLE is set because of a state flip or an attribute write that selectors alone can read, and for nothing else: the style engine
	// clears it again when no selector reads what changed on this element (Dom::get_style_maybe_nodes()). Any other write of DIRTY_STYLE ends it.
	bool style_maybe = false;
	// The node's position among its siblings may have changed (a child came or went beside it, or it was put in): what a structural
	// selector on an ancestor of a descendant reads. Cleared with the style bits.
	bool style_structural = false;
	// The dirty bits an ancestor climb has taken through this node in the epoch `climb_epoch` (Dom::note_dirty_cleared()): a climb that
	// reaches such a node need not go on (everything above it carries them).
	uint8_t climbed = 0;
	// A part of a form control that the user agent made (the thumb of a range, the picker of a select): a real element so the
	// cascade, layout, hit testing and transitions treat it like any other, but not part of the document the script sees. It
	// is a child of its control, after the control's own children; children, innerHTML, textContent and the structural
	// selectors all skip it. Its tag is the reserved name of the part (`-godot-pe-slider-thumb`), which is what the
	// pseudo-element selectors (`input::-webkit-slider-thumb`) match.
	bool internal = false;
	// An element the view places or syncs with a whole-page scan of its own (Dom::get_registry()): a <godot-slot>, <video>, <iframe> or
	// <lottie>, and an <img> that has named an animation as its src (sticky: the view still has to let go of the animation when the src
	// changes to something else).
	bool media_candidate = false;
	// A text node a component's template made: markup the author wrote, so a `{{ }}` in it is an interpolation (binding scans text
	// nodes that were parsed, which have a source span, or came from a row or a template).
	bool from_template = false;
	// A text node the parser made, whose text no script has written since (what has a span, but kept when the spans are not:
	// Dom::set_keep_source_spans()). A `{{ }}` in it is an interpolation.
	bool from_markup = false;
	// Markup a mod wrote that is not on the mod's own page (task 823): it is never bound (`bind:`, `{{ }}`), its `on:` attributes
	// never run, and it cannot act on the rest of the page (a label's `for`, `popovertarget`, a form). A copy of it is inert too.
	bool inert = false;
	// The host of a confined mod's component on a page that is not the mod's (task 829): what it paints and hit tests stays inside
	// its box, and a query from outside does not go into it. Its content is `inert`.
	bool mod_box = false;
	bool special_paint = false; // The tag is one the display list paints in its own way (a form control, a picture, a video, a label): set with the tag, so the cull test is one bit and not 19 name compares

	// Everything of four bytes, together after the flags (the order of this struct is its size: task 693).
	uint32_t climb_epoch = 0;
	uint32_t state = 0;
	uint32_t generation = 0;
	// Per-node slot for the style engine (index into StyleEngine's computed style storage).
	int32_t style_index = -1;

	NodeId parent = INVALID_NODE;
	NodeId first_child = INVALID_NODE;
	NodeId last_child = INVALID_NODE;
	NodeId prev_sibling = INVALID_NODE;
	NodeId next_sibling = INVALID_NODE;
	// Where the node was in the parsed text (its span, its start tag's, its attributes') is not here: Dom::get_span() and the others (task 769).

	// Elements.
	StringName tag; // Lower-case local name ("div", "inventory-slot").
	StringName id; // Cached from the id attribute.
	LocalVector<StringName> classes; // Cached from the class attribute.
	LocalVector<Attribute> attributes;

	// Text and comments.
	String text;
};

// A name the engine writes itself, in lower case: looking up an attribute by it does not read its letters, as it does for a script's name.
class AttrName : public StringName {
public:
	explicit AttrName(const char *p_name) :
			StringName(p_name) {
#ifdef DEV_ENABLED
		for (const char *c = p_name; *c; c++) {
			CRASH_COND(*c >= 'A' && *c <= 'Z');
		}
#endif
	}
};

// Whether the display list paints an element of this tag in its own way (Node::special_paint).
bool html_ui_tag_paints_specially(const StringName &p_tag);

class Dom;

// Translates what a page shows without touching the DOM: the text of a text node and the value of a translatable attribute
// (placeholder, title, alt, aria-label, a button's value). The source stays in the DOM (textContent, innerHTML and the
// editor see it); layout and the form controls read the translated form through Dom::get_display_text() and
// Dom::get_display_attribute(). Implemented by the view (view/html_localization.cpp).
class TextLocalizer {
public:
	virtual ~TextLocalizer() {}
	// Returns true and the text to show when the node is translated; false to show the source. r_paragraph: the text came from the
	// translation of a whole paragraph, so it depends on the text of the node's siblings and is asked again after any change.
	virtual bool localize_text(const Dom &p_dom, NodeId p_text_node, String &r_out, bool &r_paragraph) = 0;
	virtual bool localize_attribute(const Dom &p_dom, NodeId p_element, const StringName &p_name, const String &p_source, String &r_out) = 0;
	// A translated paragraph may order the elements of a container (the paragraph or an element in it) differently from the source:
	// true with the container's element children in the order to show them in. Text nodes keep their places between the elements.
	virtual bool localize_order(const Dom &p_dom, NodeId p_container, LocalVector<NodeId> &r_elements) { return false; }
};

// What makes the text of a `style` attribute that was left unwritten (Node::style_text_lazy): the style engine, from the declarations it holds.
class StyleTextProvider {
public:
	virtual ~StyleTextProvider() {}
	virtual String style_text_for(NodeId p_node) = 0;
	virtual void dom_gone(class Dom *p_dom) = 0; // the Dom is destroyed: forget it
};

class Dom {
public:
	// The document's compatibility mode, which the parser sets from its doctype (HTML "quirks mode").
	enum CompatMode : uint8_t {
		COMPAT_NO_QUIRKS,
		COMPAT_LIMITED_QUIRKS,
		COMPAT_QUIRKS,
	};

private:
	LocalVector<Node> nodes;
	TextLocalizer *localizer = nullptr;
	// Localisation (view/html_localization.h): what a text node shows, cached against the source text it was made from and
	// localization_generation. Kept here and not in the node, which almost never has one (a page without a localiser has none; a node's
	// entry goes with the node). Reading it is get_display_text().
	struct DisplayCache {
		String text;
		String source;
		uint32_t generation = 0;
		uint64_t version = 0; // paragraph translations (view/html_localization.cpp) depend on the siblings: see Dom::version
		bool paragraph = false;
	};
	mutable HashMap<NodeId, DisplayCache> display_cache;
	StyleTextProvider *style_text_provider = nullptr;
	Vector<String> view_transition_types; // set_view_transition()
	uint32_t localization_generation = 1; // Bumped when the locale, or an attribute that decides translation, changes.
	// Where nodes and attributes came from in the parsed text (task 769), kept beside the nodes and not in them: a node made by script has none and
	// pays only a slot it may not even have (source_slot ends at the last node that has a record). A node's record in source_pool is its span
	// (begin, end); an element's goes on with the end of its start tag (which begins where the element does), the count of attribute entries n,
	// and 4 ints for each: the attribute's span and its value's, in the order of Node::attributes. source_slot[id] is the record's place in the pool plus one, 0 for none.
	// A record that moved or went leaves a hole, which source_garbage counts: _source_compact() closes them.
	bool keep_source_spans = true; // set_keep_source_spans()
	LocalVector<uint32_t> source_slot;
	LocalVector<int32_t> source_pool;
	uint32_t source_garbage = 0;
	uint32_t _source_size(bool p_element, int32_t p_attributes) const { return p_element ? 4 + 4 * (uint32_t)p_attributes : 2; }
	uint32_t _source_record(NodeId p_node, bool p_make, int32_t p_attributes);
	void _source_erase(NodeId p_node, NodeType p_type);
	void _source_compact();
	void _source_remove_attribute(NodeId p_node, uint32_t p_index);
	void _source_clear() {
		source_slot.clear();
		source_pool.clear();
		source_garbage = 0;
	}
	LocalVector<NodeId> free_list;
	LocalVector<NodeId> destroyed_elements; // for the style engine to forget, because their slots are given to new nodes at once (take_destroyed_elements())
	LocalVector<int32_t> released_styles; // the style slots of destroyed nodes, for the style engine to let go of (take_released_styles())
	NodeId _first_element_by_id(const StringName &p_id) const; // the first in tree order, whoever wrote it
	NodeId _element_by_id_of(const StringName &p_id, bool p_inert, NodeId p_else) const;
	// Every element of the document that has an id, by id. Built by the first get_element_by_id() and kept up to date by an insert, a
	// removal and a change of id after that, so the next question does not walk the page again. `first` is the one in tree order (known
	// at once when the id is on one element, worked out by one walk when several have it and the set changed, INVALID_NODE until then).
	struct IdEntry {
		LocalVector<NodeId> nodes;
		NodeId first = INVALID_NODE;
	};
	mutable HashMap<StringName, IdEntry> id_index;
	mutable bool id_index_dirty = true; // not built (or thrown away): the next question builds it
	void _id_index_add(NodeId p_node, bool p_in_tree_order = false) const;
	void _id_index_remove(NodeId p_node, const StringName &p_id) const;
	void _id_index_add_subtree(NodeId p_root) const;
	void _id_index_remove_subtree(NodeId p_root) const;
	uint64_t version = 0; // Bumped by every mutation.
	uint64_t content_version = 0; // Bumped by every mutation except a change of element state bits (:hover, :active, :focus ...).
	CompatMode compat_mode = COMPAT_NO_QUIRKS;
	bool input_prompt_seen = false; // A <godot-input> element was created: the view scans for them (view/html_view_scopes.cpp).
	HashSet<StringName> on_attributes; // every `on:<event>` attribute name set on any element since the document was made (lower case): see has_seen_on_attribute()
	bool form_part_seen = false; // An <input>, <textarea>, <select>, <progress>, <meter> or <form> was created: the form layer has controls to look for (FormControls::sync_parts)
	bool text_control_seen = false; // An <input>, <textarea> or <select> was created: the form controls look for the boxes of text controls (FormControls::prepare)
	bool media_slot_seen = false; // A <godot-slot>, <video>, <iframe> or <lottie> was created, or a src names a .json or .lottie file: the view places slots and syncs media (HtmlView::_position_slots)
	LocalVector<StyleInvalidation> style_invalidations;
	bool invalidations_overflowed = false;
	LocalVector<NodeId> top_layer; // Back to front: the last element is drawn on top (Top Layer, CSS Position 4).
	uint64_t top_layer_version = 0;
	HashMap<NodeId, NodeId> implicit_anchors; // popover -> the element that invoked it (position-anchor: auto)
	void _top_layer_prune(NodeId p_removed_root);

	// The elements the view's whole-page scans look for, in tree order, so a change to the page does not walk it to find them again
	// (task 624): rebuilt by one walk of the document the first time they are asked for after an element of the kind came into the
	// document or went out of it, and left alone by every other change.
	mutable LocalVector<NodeId> registries[2];
	mutable bool registry_dirty[2] = { true, true };
	HashSet<NodeId> video_nodes; // every <video> that is alive, attached or not (video controls are made for those too)
	uint8_t _registry_bits(NodeId p_node) const;
	void _registry_subtree_changed(NodeId p_root, NodeId p_parent);
	void _note_src(NodeId p_node, const String &p_value);
	void _note_attribute_name(const StringName &p_name);
	int32_t max_nodes = INT32_MAX; // Limits (dom/html_limits.h); the parser and script-made nodes stop here.
	int32_t max_depth = INT32_MAX;
	bool dir_auto_possible = false; // some element may be dir=auto (or is a <bdi>): text changes can change a direction
	LocalVector<Touch> touched; // Attribute, text and state changes since clear_touched(); see get_touched().
	bool touched_overflowed = false;
	_FORCE_INLINE_ void _bump_touched(NodeId p_node, const StringName &p_name) {
		version++;
		content_version++;
		note_touched(p_node, p_name);
	}
	// A mutation nobody can say a node for (an insertion, a removal, a new node, the top layer): whoever reads the touched list starts over.
	// p_forms_matter false: the change cannot reach a form control (a node made and not yet inserted, a subtree with no control in it put
	// somewhere no control looks at), so the form layer need not scan the tree for it.
	_FORCE_INLINE_ void _bump_unlogged(bool p_forms_matter = true) {
		version++;
		content_version++;
		touched_overflowed = touched_overflowed || p_forms_matter;
	}
	bool _structure_matters_to_forms(NodeId p_subtree, NodeId p_parent) const;
	bool track_tree_changes = false; // log INVALIDATE_TREE on insertions and removals (the style engine turns it on while a :has() selector exists)
	void _invalidate_dir_auto_from(NodeId p_element);
	void _log_class_difference(NodeId p_node, const LocalVector<StringName> &p_before, const LocalVector<StringName> &p_after);
	void _log_invalidation(NodeId p_node, InvalidationKind p_kind, const StringName &p_name, uint32_t p_state_bits = 0);

	// Position of each element among its parent's element children, for :nth-child() on long lists (a walk per element is
	// quadratic). Filled a parent at a time, thrown away when the document changes.
	mutable uint64_t sibling_cache_version = UINT64_MAX;
	mutable LocalVector<int32_t> sibling_cache_position;
	mutable LocalVector<int32_t> sibling_cache_total;
	// The same among the siblings of one tag, for :nth-of-type() and :first-of-type (the parts of a control are left out, as the
	// selectors leave them out), filled a parent at a time like the two above and thrown away with them.
	mutable LocalVector<int32_t> type_cache_position;
	mutable LocalVector<int32_t> type_cache_total;
	void _sibling_cache_validate() const;
	// Work counters for the tests that hold a cost flat as a page grows (nodes and siblings visited, not time).
	mutable uint64_t sibling_scan_steps = 0;
	uint64_t dirty_ancestor_steps = 0; // ancestors a dirty mark walked up through (a work counter for the tests)
	mutable uint64_t id_index_walk_steps = 0;
	mutable uint64_t page_walk_steps = 0;

	// The nodes that have a dirty byte: every write of one goes through _set_dirty(), which lists the node the first time its byte is not
	// zero, so the stages that read dirty bits look at this list and not at the whole document (the cost of a frame follows what changed,
	// not the size of the page). A node may stay in the list after its bits were cleared (the style stage clears its own): compact_dirty_nodes()
	// drops those. Entries are unique and in no particular order.
	LocalVector<NodeId> dirty_nodes;
	LocalVector<NodeId> moved_nodes; // see mark_transform_moved()
	_FORCE_INLINE_ void _set_dirty(NodeId p_node, uint8_t p_flags, bool p_paint_self = false, bool p_moved_only = false) {
		Node &n = nodes[p_node];
		n.dirty |= p_flags;
		if (p_flags & DIRTY_STYLE) {
			n.style_inline_only = false; // whoever else asks for the style wants the cascade
			n.style_maybe = false;
		}
		if (p_flags & (DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST)) {
			n.layout_one_value = LAYOUT_ONE_NONE;
			n.layout_containing_only = false;
			n.layout_geometry_only = false;
		}
		if (p_paint_self) {
			n.paint_moved_only = p_moved_only && (!n.dirty_paint_self || n.paint_moved_only); // any other paint write on the node in the same frame ends it
			n.dirty_paint_self = true;
		}
		if (n.dirty && !n.in_dirty_list) {
			n.in_dirty_list = true;
			dirty_nodes.push_back(p_node);
		}
	}
	void _mark_dirty_up(NodeId p_node, uint8_t p_flags, bool p_moved_only = false);
	void _climb_dirty(NodeId p_node, uint8_t p_up);
	void _mark_style_maybe(NodeId p_node);
	uint32_t dirty_epoch = 1;
	LocalVector<NodeId> style_maybe_nodes;
	void _mark_child_list_dirty(NodeId p_parent);
	void _mark_subtree_dirty(NodeId p_root, uint8_t p_flags);
	void _mark_siblings_style_dirty(NodeId p_parent, NodeId p_except);
	void _mark_last_element_style_dirty(NodeId p_prev);
	void _mark_siblings_for_change(NodeId p_parent, NodeId p_prev, NodeId p_next);
	uint8_t _sibling_reads_of(const Node &p_node) const;
	LazyBox<SiblingReads> sibling_reads; // made when the style engine gives it (a Dom with no style engine reads every sibling)
	const SiblingReads &_reads() const;
	NodeId _alloc_node(NodeType p_type);
	void _unlink(NodeId p_child);
	void _link(NodeId p_parent, NodeId p_child, NodeId p_reference);
	bool _can_insert(NodeId p_parent, NodeId p_child) const;

public:
	// Node 0 is the document. After parsing, the document's element child is <html>, with <head> and <body>.
	Dom();
	~Dom();

	void clear();
	uint64_t get_version() const { return version; }
	// get_version() without the changes of state bits: what the pointer, the focus and the form controls do to the page as they go.
	uint64_t get_content_version() const { return content_version; }
	bool has_seen_input_prompt() const { return input_prompt_seen; }
	// Whether any element has had the `on:<event>` attribute p_name names (lower case, "on:click") set: a page whose elements never had one
	// has no `on:` handler for that event, so the view does not build the event only to look for it. Sticky: never cleared.
	bool has_seen_on_attributes() const { return !on_attributes.is_empty(); }
	bool has_seen_on_attribute(const StringName &p_name) const { return on_attributes.has(p_name); }
	// Whether the page may hold anything HtmlView::_position_slots() places or syncs. Sticky: never cleared (a page that had one keeps being walked).
	bool has_seen_media_or_slot() const { return media_slot_seen; }
	bool has_seen_text_control() const { return text_control_seen; }
	// Whether a form control or a form was ever made here. Sticky. A page for which this is false has nothing for the form layer to look at.
	bool has_seen_form_part() const { return form_part_seen; }

	_FORCE_INLINE_ uint32_t size() const { return nodes.size(); }
	// Limits. The Dom never fails a create_*() call itself (too much of the view assumes they work); the code that makes nodes
	// from outside content asks is_full() first, and insertions that would nest deeper than max_depth are refused.
	void set_limits(int32_t p_max_nodes, int32_t p_max_depth) {
		max_nodes = p_max_nodes;
		max_depth = p_max_depth;
	}
	int32_t get_max_nodes() const { return max_nodes; }
	int32_t get_max_depth() const { return max_depth; }
	uint32_t get_live_node_count() const { return nodes.size() - free_list.size(); }
	bool is_full() const { return (int64_t)get_live_node_count() >= (int64_t)max_nodes; }
	int32_t get_depth(NodeId p_node) const; // Elements between the node and the document: <html> is 1.
	int32_t get_subtree_height(NodeId p_node) const; // 1 for a node with no children.
	_FORCE_INLINE_ bool is_alive(NodeId p_node) const { return p_node < nodes.size() && nodes[p_node].type != NODE_FREE; }
	_FORCE_INLINE_ bool is_alive(NodeId p_node, uint32_t p_generation) const { return is_alive(p_node) && nodes[p_node].generation == p_generation; }
	_FORCE_INLINE_ const Node &get(NodeId p_node) const { return nodes[p_node]; }
	_FORCE_INLINE_ Node &get_mut(NodeId p_node) { return nodes[p_node]; }

	NodeId get_document() const { return 0; }
	NodeId get_document_element() const; // <html>
	NodeId get_head() const;
	NodeId get_body() const;

	// A page with no doctype or an old one lays out as the 2000s browsers did (the Quirks Mode Standard: table cell heights, body
	// height, fonts in tables); limited quirks (the transitional doctypes) keep only the line height quirk.
	CompatMode get_compat_mode() const { return compat_mode; }
	void set_compat_mode(CompatMode p_mode) { compat_mode = p_mode; }
	bool is_quirks_mode() const { return compat_mode == COMPAT_QUIRKS; }
	bool has_line_height_quirk() const { return compat_mode != COMPAT_NO_QUIRKS; }

	NodeId create_element(const StringName &p_tag);
	// A detached copy of the subtree under p_source in one pass (task 724), for a row made from a template: what create_element(),
	// set_attribute() and append_child() make of it one call at a time, without the work they do for a node already in a page (a walk of the
	// copied subtree for each ancestor, the class names split and interned again, a log entry). Elements keep their attributes, with the span
	// of each value, id and classes; text keeps its text and span; comments are left out; nodes stop coming when the page is full. r_pairs gets
	// (source, copy) for each element, in document order. The copy is marked dirty by whoever puts it in a tree, as any new subtree is.
	NodeId clone_subtree(NodeId p_source, LocalVector<NodeId> &r_pairs);
	// Inert markup (Node::inert) may act only on other inert markup: true when p_to is not.
	// Set with the first Node::mod_box: the style engine looks for a confined mod's picker only then (task 924).
	bool has_mod_boxes = false;
	bool reaches_out(NodeId p_from, NodeId p_to) const { return p_from != INVALID_NODE && p_to != INVALID_NODE && get(p_from).inert && !get(p_to).inert; }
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

	// The top layer: an ordered list of elements drawn above the rest of the view whatever the z-index, clipping, transforms
	// and stacking contexts of their ancestors, each with a ::backdrop box behind it. Adding an element that is already in it
	// moves it to the front. Removing an element from the document (or moving it) takes it, and what is below it, out.
	// A transform (or a filter) came or went, and nothing else that layout reads.
	// The element's style changed in a way that needs layout. p_geometry_only: nothing that changed is one of what the boxes are made from (see
	// STYLE_DIFF_LAYOUT_SHAPE), and no other layout cause has marked the element since the layout last cleared it, so the layout may keep its boxes.
	void mark_layout_dirty(NodeId p_node, bool p_geometry_only) {
		const bool only = p_geometry_only && (!(nodes[p_node].dirty & (DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST)) || nodes[p_node].layout_geometry_only);
		mark_dirty(p_node, DIRTY_LAYOUT | DIRTY_PAINT);
		nodes[p_node].layout_geometry_only = only;
	}
	void mark_containing_dirty(NodeId p_node) {
		const bool only = !(nodes[p_node].dirty & (DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST)) || nodes[p_node].layout_containing_only;
		mark_dirty(p_node, DIRTY_LAYOUT | DIRTY_PAINT);
		nodes[p_node].layout_containing_only = only;
	}

	// The element's transform (or its perspective) is another one now. That lays nothing out, but what the element reaches counts in the
	// scroll range of what it is in: LayoutEngine::refresh_moved_overflow() settles it from this list.
	void mark_transform_moved(NodeId p_node) {
		if (moved_nodes.is_empty() || moved_nodes[moved_nodes.size() - 1] != p_node) {
			moved_nodes.push_back(p_node);
		}
	}
	const LocalVector<NodeId> &get_moved_nodes() const { return moved_nodes; }
	void clear_moved_nodes() { moved_nodes.clear(); }

	void top_layer_add(NodeId p_element);
	void top_layer_remove(NodeId p_element);
	_FORCE_INLINE_ bool is_in_top_layer(NodeId p_element) const { return p_element < nodes.size() && (nodes[p_element].state & STATE_TOP_LAYER) != 0; }
	_FORCE_INLINE_ const LocalVector<NodeId> &get_top_layer() const { return top_layer; }
	_FORCE_INLINE_ uint64_t get_top_layer_version() const { return top_layer_version; }
	// The implicit anchor of an element (CSS Anchor Positioning 1, 2.3): what `position-anchor: auto` refers to. A popover opened by
	// a button with popovertarget (or show_popover with a source) has the button.
	void set_implicit_anchor(NodeId p_element, NodeId p_anchor);
	NodeId get_implicit_anchor(NodeId p_element) const;

	// Tree mutation. Each marks the affected nodes dirty and bumps the version.
	void append_child(NodeId p_parent, NodeId p_child);
	void insert_before(NodeId p_parent, NodeId p_child, NodeId p_reference); // p_reference INVALID_NODE = append.
	void remove_child(NodeId p_child); // Detaches; the subtree stays alive until destroy_subtree().
	void destroy_subtree(NodeId p_node); // Detaches if attached and frees every node of the subtree (generation bump).

	// Attributes. Setting "id" or "class" refreshes the cached id/classes.
	const String *get_attribute(NodeId p_node, const StringName &p_name) const; // nullptr when absent.
	bool has_attribute(NodeId p_node, const StringName &p_name) const;
	const String *get_attribute(NodeId p_node, const AttrName &p_name) const;
	const String *get_attribute_lowered(NodeId p_node, const StringName &p_name) const; // the name is lower case already (a selector's): it is not read for capitals
	static uint64_t get_name_normalisation_count(); // tests: attribute names read for capital letters on this thread since it began
	bool has_attribute(NodeId p_node, const AttrName &p_name) const { return get_attribute(p_node, p_name) != nullptr; }
	void set_attribute(NodeId p_node, const StringName &p_name, const String &p_value);
	// Where the node came from in the parsed text (code points, see SourceSpan): invalid for a node made by script or implied by the parser, and
	// again once its text or an attribute's value is changed. An element's span runs from its start tag through its end tag; the span of an
	// attribute is `name="value"`, and its value's span is the value between the quotes (invalid for a bare attribute). An element's start tag
	// begins where the element does (set_span() and set_start_tag_span() refuse a different begin once the other is set).
	// Off (html_ui/debug/keep_source_spans, for a game that never opens a tool): the setters below keep nothing and every span
	// reads as invalid. Node::from_markup is kept all the same.
	void set_keep_source_spans(bool p_keep) {
		keep_source_spans = p_keep;
		if (!p_keep) {
			_source_clear();
		}
	}
	bool is_keeping_source_spans() const { return keep_source_spans; }
	SourceSpan get_span(NodeId p_node) const;
	SourceSpan get_start_tag_span(NodeId p_node) const;
	SourceSpan get_attribute_span(NodeId p_node, uint32_t p_index) const;
	SourceSpan get_attribute_value_span(NodeId p_node, uint32_t p_index) const;
	void set_span(NodeId p_node, SourceSpan p_span);
	void set_start_tag_span(NodeId p_node, SourceSpan p_span);
	// Makes room for p_count attributes' spans (the parser, before it sets them).
	void reserve_attribute_spans(NodeId p_node, uint32_t p_count);
	void set_attribute_spans(NodeId p_node, uint32_t p_index, SourceSpan p_span, SourceSpan p_value_span);
	// Gives p_to the value spans of p_from's attributes (a clone: its attributes are the same, in the same order).
	void copy_attribute_value_spans(NodeId p_from, NodeId p_to);
	// Writes the spans of the nodes again with no room to spare (a parse that is done: the vectors grow by half again as they fill).
	void trim_source() { _source_compact(); }
	// The heap the spans of the nodes take, for the tests.
	uint64_t get_source_bytes() const { return (uint64_t)source_slot.size() * 4 + (uint64_t)source_pool.size() * 4; }
	void remove_attribute(NodeId p_node, const StringName &p_name);
	// The `style` attribute written from script as typed values (StyleEngine::set_inline_typed()) is not turned into text until it is read:
	// every accessor above does that for the node asked about, and so must a reader that walks Node::attributes itself
	// (materialize_style_text()). note_style_text_written() is the rest of what set_attribute("style") does (the invalidation, the dirty
	// bits, the touched log), and leaves the old text where it is.
	void set_style_text_provider(StyleTextProvider *p_provider) { style_text_provider = p_provider; }
	bool is_style_text_lazy(NodeId p_node) const { return is_alive(p_node) && nodes[p_node].style_text_lazy; }
	void note_style_text_written(NodeId p_node);
	void materialize_style_text(NodeId p_node) const;
	bool has_class(NodeId p_node, const StringName &p_class) const;
	// Recomputes Node::id and Node::classes from the attributes. For code (the parser) that fills Node::attributes
	// directly; set_attribute()/remove_attribute() already keep them in step.
	void refresh_attribute_caches(NodeId p_node);

	void set_text(NodeId p_node, const String &p_text); // Text and comment nodes.
	String get_text_content(NodeId p_node) const; // Concatenated descendant text, like Node.textContent.
	// The localisation hooks. Without a localizer (or for a node it leaves alone) these are the source.
	void set_localizer(TextLocalizer *p_localizer) { localizer = p_localizer; }
	// The element children of a container in the order a translated paragraph shows them in (see TextLocalizer::localize_order()); false
	// when that is their DOM order.
	bool get_display_element_order(NodeId p_container, LocalVector<NodeId> &r_elements) const { return localizer && localizer->localize_order(*this, p_container, r_elements); }
	void bump_localization() { localization_generation++; }
	uint32_t get_localization_generation() const { return localization_generation; }
	const String &get_display_text(NodeId p_text_node) const;
	// The text was translated as a part of a paragraph (so a change to a sibling can change it): read it after get_display_text().
	bool is_display_paragraph(NodeId p_text_node) const {
		const DisplayCache *c = display_cache.getptr(p_text_node);
		return c && c->paragraph;
	}
	String get_display_attribute(NodeId p_element, const StringName &p_name) const; // Empty when the attribute is absent.
	String get_display_text_content(NodeId p_node) const; // get_text_content() of what is shown.
	void set_text_content(NodeId p_node, const String &p_text); // Replaces all children with one text node.

	void set_state(NodeId p_node, uint32_t p_state_bits, bool p_on); // Marks style dirty on change.
	// The active view transition, as the selectors :active-view-transition and :active-view-transition-type() read it: the document element's
	// STATE_VT_* bits, and the types. Sets them on the document element now, and on the next document's too (set_view_transition() again).
	void set_view_transition(bool p_active, const Vector<String> &p_types);
	const Vector<String> &get_view_transition_types() const { return view_transition_types; }

	// The first element with the id that is no confined mod's (Node::inert), else the first of the mod's.
	NodeId get_element_by_id(const StringName &p_id) const;
	// The same without the mods': what the game's own code asks for.
	NodeId get_game_element_by_id(const StringName &p_id) const;
	// What p_from's `for`, `popovertarget`, `aria-controls`... names: the game's own never reaches into a mod's markup, and a
	// mod's prefers its own (task 829).
	NodeId get_referenced_element(NodeId p_from, const StringName &p_id) const;
	// 1-based position of an element among its siblings that are elements, counted from the start and from the end.
	void get_element_sibling_position(NodeId p_node, int32_t &r_from_start, int32_t &r_from_end) const;
	// The same among the element siblings that have the node's tag and are not parts of a control. For an element that is not itself a
	// part of a control (a part has no cached position: false is returned and the caller counts by hand).
	bool get_element_type_position(NodeId p_node, int32_t &r_from_start, int32_t &r_from_end) const;
	enum RegistryKind {
		REGISTRY_MEDIA_SLOT, // what HtmlView::_position_slots() places or syncs: slots, <video>, <iframe>, <lottie>, an <img> of an animation
		REGISTRY_PROMPT, // <godot-input>
	};
	// The elements of the document of that kind, in tree order (rebuilt by one walk when the set changed).
	const LocalVector<NodeId> &get_registry(RegistryKind p_kind) const;
	// Every <video> element that is alive, in the order they were made (node index), in the document or not.
	void get_video_nodes(LocalVector<NodeId> &r_nodes) const;
	// Cost counters, for the tests: siblings walked to find a position (:nth-child(), :nth-of-type(), :first-of-type ...), nodes walked to
	// build the id index, and nodes walked by the whole-page scans of the view (slots and media, prompts, video controls).
	uint64_t get_sibling_scan_steps() const { return sibling_scan_steps; }
	uint64_t get_dirty_ancestor_steps() const { return dirty_ancestor_steps; }
	static uint64_t get_subtree_visits(); // nodes a whole-subtree dirty mark walked through, counted for the tests: a row put together bottom up walks a node once for each ancestor
	static uint64_t get_class_split_count(); // class values split into names so far, process wide (each name is interned)
	uint64_t get_id_index_walk_steps() const { return id_index_walk_steps; }
	uint64_t get_page_walk_steps() const { return page_walk_steps; }
	void note_page_walk(uint64_t p_nodes) const { page_walk_steps += p_nodes; }
	void note_sibling_scan(uint64_t p_steps) const { sibling_scan_steps += p_steps; }

	// Tree-order traversal helpers. p_root bounds the walk; INVALID_NODE when done.
	NodeId next_in_tree_order(NodeId p_node, NodeId p_root) const;
	NodeId next_skipping_children(NodeId p_node, NodeId p_root) const;
	bool is_inclusive_ancestor(NodeId p_ancestor, NodeId p_node) const;

	void mark_dirty(NodeId p_node, uint8_t p_flags) { _mark_dirty_up(p_node, p_flags); }
	// The node's paint changed because its transform did (STYLE_DIFF_PAINT | STYLE_DIFF_MOVED and nothing else): DIRTY_PAINT as mark_dirty() sets it,
	// and Node::paint_moved_only while no other paint write follows or came first.
	void mark_paint_moved(NodeId p_node) { _mark_dirty_up(p_node, DIRTY_PAINT, true); }
	// Sets bits on one node only (no ancestors learn of it): for the stages that mark nodes while they run.
	void add_dirty_bits(NodeId p_node, uint8_t p_flags) { _set_dirty(p_node, p_flags, (p_flags & DIRTY_PAINT) != 0); }
	// The nodes that may have a dirty bit set: every one that has is in it, some that no longer have are too (see _set_dirty()).
	const LocalVector<NodeId> &get_dirty_nodes() const { return dirty_nodes; }
	// The elements destroyed since the last call. What is kept by NodeId is the old element's until it is dropped: the next node made gets
	// the same id, and is alive.
	void take_destroyed_elements(LocalVector<NodeId> &r_nodes) {
		for (const NodeId n : destroyed_elements) {
			r_nodes.push_back(n);
		}
		destroyed_elements.clear();
	}
	bool has_destroyed_elements() const { return !destroyed_elements.is_empty(); }
	// The style slots (Node::style_index) of the nodes destroyed since the last call: each held one reference on its slot.
	void take_released_styles(LocalVector<int32_t> &r_slots) {
		for (const int32_t s : released_styles) {
			r_slots.push_back(s);
		}
		released_styles.clear();
	}
	// Drops the nodes whose dirty byte is zero (or that are gone) from get_dirty_nodes(). O(its length).
	void compact_dirty_nodes();
	// Tests: whether every node with a dirty bit is in get_dirty_nodes() (a write that went around _set_dirty() breaks it).
	bool dirty_list_complete() const;
	// Class, id, attribute and state changes since the style engine last consumed them (StyleEngine::update() clears
	// them). The engine reads them to restyle only the descendants and siblings that a selector can see the change from.
	// When the log overflowed, entries were dropped: the consumer must treat every dirty node as changed in unknown ways.
	const LocalVector<StyleInvalidation> &get_style_invalidations() const { return style_invalidations; }
	bool style_invalidations_overflowed() const { return invalidations_overflowed; }
	void clear_style_invalidations() {
		style_invalidations.clear();
		invalidations_overflowed = false;
		clear_style_maybe_nodes();
	}
	// The nodes whose DIRTY_STYLE is there only because of a state flip or a selector-only attribute write (Node::style_maybe): the style
	// engine takes the bit off the ones no selector reads, then clears the list. (Past MAX_STYLE_MAYBE the writes just mark, as before.)
	static constexpr uint32_t MAX_STYLE_MAYBE = 1024;
	const LocalVector<NodeId> &get_style_maybe_nodes() const { return style_maybe_nodes; }
	void clear_style_maybe_nodes() {
		for (const NodeId n : style_maybe_nodes) {
			if (n < nodes.size()) {
				nodes[n].style_maybe = false;
			}
		}
		style_maybe_nodes.clear();
	}
	// A stage cleared dirty bits: the climbs that were recorded as done no longer say what the ancestors carry.
	void note_dirty_cleared() { dirty_epoch++; }
	// Which nodes changed since the form controls last looked (FormControls::sync_parts() is the only reader, and clears the list): an
	// attribute (name = which; removing one too), the text of a text node, or element state bits (name empty). Every other mutation
	// (nodes made, inserted, removed, the top layer) sets touched_overflow() instead, and so does a list longer than MAX_TOUCHED:
	// the reader then treats the whole tree as changed. Cheap enough to keep on for a Dom nobody reads (it stops at MAX_TOUCHED).
	static constexpr uint32_t MAX_TOUCHED = 256;
	const LocalVector<Touch> &get_touched() const { return touched; }
	bool touched_overflow() const { return touched_overflowed; }
	// A change made without Dom's own setters (FormControls writes a typed value straight into its attribute): the reader still sees it.
	// Bumps nothing, so it is looked at together with the next real mutation, as it always was.
	void note_touched(NodeId p_node, const StringName &p_name) {
		if (touched.size() < MAX_TOUCHED) {
			touched.push_back({ p_node, p_name });
		} else {
			touched_overflowed = true;
		}
	}
	void clear_touched() {
		touched.clear();
		touched_overflowed = false;
	}
	void set_track_tree_changes(bool p_track) { track_tree_changes = p_track; }
	// What the sheets read of an element's place among its siblings: a child put in or taken out marks only the siblings that can see it.
	// The style engine sets it from its rules at each update (p_owner and p_serial say whose it is and which version of the rules), and
	// until then every sibling after the change is marked.
	void set_sibling_reads(const SiblingReads &p_reads, const void *p_owner, uint64_t p_serial) {
		SiblingReads &r = sibling_reads.make();
		r = p_reads;
		r.owner = p_owner;
		r.serial = p_serial;
	}
	bool has_sibling_reads_from(const void *p_owner, uint64_t p_serial) const { return sibling_reads.is_made() && sibling_reads->owner == p_owner && sibling_reads->serial == p_serial; }
	void mark_all_dirty(uint8_t p_flags);

	// Serialisation (innerHTML/outerHTML): HTML syntax, escaping per the HTML spec's serialisation algorithm.
	String serialize_children(NodeId p_node) const;
	String serialize(NodeId p_node) const;
};

} // namespace HtmlUI
