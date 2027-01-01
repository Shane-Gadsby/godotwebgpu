/**************************************************************************/
/*  html_accessibility.h                                                  */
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

#include "../dom/html_dom.h"

#include "core/math/rect2.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "servers/display/accessibility_server_enums.h"

class HtmlView;

namespace HtmlUI {

class AccessibilityBuilder;

// The accessibility tree of one HtmlView (HTML-AAM, ARIA 1.2, Accessible Name and Description Computation 1.2).
//
// Three layers, so each can be tested alone:
//   1. A11yTree: a plain model built from the DOM, the computed styles, the layout and the form state. Roles, names,
//      descriptions, states, bounds and actions of the elements a screen reader should see. No server is involved.
//   2. Accessibility::sync_structure() / push_pending(): the difference between the model and what was last handed to an
//      A11ySink, so only created, removed and changed nodes reach it (a node's `signature` says whether it changed).
//   3. A11ySink: the AccessibilityServer (ServerSink in html_view_accessibility.cpp), or a recorder in a test.
// An element's accessibility node exists only while a screen reader is active (SceneTree::is_accessibility_enabled()), and
// the model is rebuilt only after the document, the layout, the scroll or the focus changed (and at most ten times a second
// unless the focus moved), so a game without an assistive technology pays nothing.

// What the accessibility tree says about one DOM node. -1 in a tri-state field means "does not apply".
struct A11yNode {
	NodeId node = INVALID_NODE;
	uint32_t generation = 0;
	bool is_text = false;
	bool is_pseudo = false; // generated content (::before / ::after) as static text; node is the originating element
	bool pseudo_before = false; // ::before rather than ::after
	bool is_marker = false; // the ::marker of a list item (is_pseudo too): a ROLE_LIST_MARKER node named with the marker's text, or what its counter style says to speak
	StringName aria_role; // "button", "heading", "text" for static text, "document" for the root, "" for a generic node kept for its name
	AccessibilityServerEnums::AccessibilityRole role = AccessibilityServerEnums::ROLE_CONTAINER;
	int parent = -1;
	int child_index = 0; // position among the parent's children
	Vector<int> children;

	String name;
	String description;
	String value; // what a text field, a combo box or a range says as text
	String placeholder;
	String tooltip;
	String url;
	String language;
	String shortcut;
	String role_description;

	int level = 0; // heading level, tree item level; 0 none
	int8_t checked = -1; // 0 false, 1 true, 2 mixed
	int8_t expanded = -1;
	int8_t selected = -1;
	int8_t popup = -1; // AccessibilityPopupType
	int8_t current = -1; // aria-current: AccessibilityCurrent minus 1 (0 true, 1 page, 2 step, 3 location, 4 date, 5 time); -1 none
	int8_t orientation = -1; // aria-orientation, with the default of the roles that have one: 0 horizontal, 1 vertical; -1 none
	bool disabled = false;
	bool readonly = false;
	bool required = false;
	bool invalid = false;
	bool busy = false;
	bool modal = false;
	bool multiselectable = false;
	bool visited = false;
	bool clips_children = false;
	bool focusable = false;

	int8_t live = 0; // 0 off, 1 polite, 2 assertive
	bool live_atomic = false;

	bool has_range = false;
	double range_min = 0.0, range_max = 0.0, range_value = 0.0, range_step = 0.0;
	bool range_has_value = true; // false for an indeterminate progress bar

	int list_count = -1; // lists: the number of items; list items: their 1-based index in list_index
	int list_index = -1;
	int table_rows = -1, table_columns = -1; // tables
	int row_index = -1, column_index = -1; // rows and cells, 1-based
	int row_span = 1, column_span = 1;

	Rect2 bounds; // in the view's coordinates, as drawn (the scroll applied)
	uint32_t actions = 0; // bit per AccessibilityServerEnums::AccessibilityAction

	Vector<NodeId> labelled_by, described_by, controls, flow_to;
	// A native text field (input, textarea) laid out: where the caret and the other end of the selection are, as indices into the string
	// its lines were shaped from (a field that shows its placeholder has an empty text, and the caret in it), and a hash of that string and the lines, so the
	// server's text elements are made again only when they changed. The sink reads the lines from the view.
	bool text_laid_out = false;
	int text_caret = -1;
	int text_anchor = -1;
	uint64_t text_signature = 0;
	NodeId error_message = INVALID_NODE;
	NodeId active_descendant = INVALID_NODE;

	// What the sync keys this node by: the DOM node, and for generated content which side of it.
	uint64_t key() const {
		if (!is_pseudo) {
			return (uint64_t)node;
		}
		const uint64_t which = is_marker ? 3 : (pseudo_before ? 1 : 2);
		return (uint64_t)node | (which << 32);
	}

	uint64_t signature = 0; // over everything above but parent and child_index; two builds that agree here need no update
};

struct A11yAnnouncement {
	String text;
	bool assertive = false;
};

struct A11yTree {
	Vector<A11yNode> nodes; // pre-order; nodes[0] is the document, the root that the view's own element stands for
	HashMap<NodeId, int> index; // DOM node -> its node (only nodes that are exposed; not generated content)
	HashMap<uint64_t, int> key_index; // A11yNode::key() -> its node
	Vector<A11yAnnouncement> announcements; // what the live regions that changed since the previous build say

	// The exposed node of a DOM node, or the nearest exposed ancestor's; -1 when none (the document node 0 counts).
	int find(NodeId p_node) const {
		HashMap<NodeId, int>::ConstIterator it = index.find(p_node);
		return it ? it->value : -1;
	}
	String to_text() const; // One line per node, indented: role "name" and the states, for reports and tests
	Dictionary to_dictionary() const;
};

// Where an accessibility tree goes. The server implementation calls AccessibilityServer; tests record the calls.
class A11ySink {
public:
	// Creates the element of p_node as the p_position'th child of p_parent (an invalid RID: the view's own element).
	virtual RID create(const RID &p_parent, const A11yNode &p_node, int p_position) = 0;
	// Frees an element and, with it, its children.
	virtual void free(const RID &p_rid) = 0;
	// Sets every property of the element. Elements are rebuilt wholesale by the server on any change, so the whole node is sent.
	virtual void push(const RID &p_rid, const A11yNode &p_node, const class Accessibility &p_owner) = 0;
	// Makes something the screen reader says at once: a live element under p_parent whose text is p_text, set in the same update
	// that creates it (a screen reader hears a live element when it appears or when its text changes, and a fresh element each time
	// is how the same text can be said twice). Returns the element, which the caller frees a little later; an invalid RID says the
	// sink cannot speak. Called inside the update.
	virtual RID speak(const RID &p_parent, const String &p_text, bool p_assertive) { return RID(); }
	// The text of a native text field, for the assistive technology's text interface (caret, selection, words, character bounds). A line
	// is an element under p_field made from a shaped text (p_shaped may be invalid for an empty line); p_last says that no line break
	// follows it in the field's text: the last line, or a line that ends in a soft wrap (a hard break is a character of the text, so
	// the line it ends is not "last"), so the text the assistive technology reads is the field's value. Called outside the update. An invalid RID says the sink has no text elements.
	virtual RID create_text_line(const RID &p_field, const RID &p_shaped, float p_min_height, bool p_last) { return RID(); }
	// Where each line is (view space) and the selection of the field, inside the update: p_start_line and p_end_line index p_lines, -1
	// for no selection; the characters are indices into the string the lines were shaped from. Caret = both ends the same.
	virtual void push_text(const RID &p_field, const Vector<RID> &p_lines, const Vector<Point2> &p_origins, int p_start_line, int p_start_char, int p_end_line, int p_end_char) {}
	virtual ~A11ySink() {}
};

class Accessibility {
	friend class AccessibilityBuilder;

	HtmlView *view = nullptr;

	A11yTree tree;
	bool tree_valid = false;
	bool dirty = true;
	uint32_t dirty_marks = 0;
	uint32_t rebuilds = 0;
	uint64_t built_version = UINT64_MAX;
	NodeId built_focus = INVALID_NODE;
	uint64_t last_build_ms = 0;

	struct Synced {
		RID rid;
		uint32_t generation = 0;
		uint64_t parent = UINT64_MAX; // the key of the parent's a11y node; UINT64_MAX for the root
		int position = 0;
		uint64_t signature = 0;
		bool pushed = false;
	};
	HashMap<uint64_t, Synced> synced;
	HashSet<uint64_t> pending; // keys of the nodes whose element must be sent again
	Vector<A11yAnnouncement> announced; // live region changes not yet handed out
	// Speech: what is waiting to be said, and the live elements already made for it (freed after speech_hold_ms).
	Vector<A11yAnnouncement> speech;
	struct Spoken {
		RID rid;
		uint64_t at_ms = 0;
	};
	Vector<Spoken> spoken;

	// The text elements made for a text field: the line elements, and what they were made from.
	struct TextEdit {
		uint64_t signature = 0;
		Vector<RID> lines;
		Vector<Point2> origins;
		Vector<Vector2i> ranges; // each line's [start, end] in the shaped string
	};
	HashMap<uint64_t, TextEdit> text_edits;
	void _free_text_edit(A11ySink &p_sink, uint64_t p_key, bool p_free_elements);

	void _rebuild();

public:
	Accessibility() = default; // (a view makes its own on first use, and says whose it is)
	explicit Accessibility(HtmlView *p_view) :
			view(p_view) {}
	void set_view(HtmlView *p_view) { view = p_view; }

	// Something the tree reads changed (layout, scroll, focus, environment). A DOM change is noticed by its version.
	void mark_dirty() {
		dirty = true;
		dirty_marks++;
	}
	uint32_t get_dirty_marks_for_test() const { return dirty_marks; } // how many times something asked for a rebuild
	uint32_t get_rebuild_count_for_test() const { return rebuilds; } // how many times the model was built
	// Whether the model is out of date (the document, the layout, the scroll or the focus changed since the last build).
	bool is_stale() const;
	bool focus_changed() const;
	uint64_t last_build_time() const { return last_build_ms; }
	const A11yTree &peek_tree() const { return tree; } // as last built, without rebuilding
	// The model, rebuilt first when something changed (or p_force).
	const A11yTree &get_tree(bool p_force = false);
	// Builds the model from scratch into r_tree, for the previous tree p_previous (live regions announce what changed against it).
	void build(A11yTree &r_tree, const A11yTree *p_previous);

	// ---- Synchronisation with a sink ----
	// Creates, frees and orders the elements so the sink holds exactly the tree's nodes; returns how many it created and freed.
	// Call outside the accessibility update. Nodes that are new or changed are queued for push_pending().
	int sync_structure(A11ySink &p_sink, const RID &p_root);
	// Makes, replaces and frees the line elements of the text fields (outside the update, after sync_structure()): a field whose text or
	// lines changed gets new ones and is queued for push_pending(). Returns how many fields changed.
	int sync_text(A11ySink &p_sink);
	// Sends the queued nodes (whole). Returns the count.
	int push_pending(A11ySink &p_sink);
	bool has_pending() const { return !pending.is_empty(); }
	// The server dropped every element (a screen reader disconnected or came back): forget them, send everything next time.
	void reset_sync();
	RID rid_of(NodeId p_node) const;
	// The element a screen reader's focus goes to: the focused DOM node's, or its nearest exposed ancestor's.
	RID focus_rid() const;
	// Live region text that changed since the last sync_structure(): handed out once.
	Vector<A11yAnnouncement> take_announcements();
	// ---- Speech (live regions and HtmlView.announce()) ----
	// A screen reader on AT-SPI hears a live element that appears or changes its text; a container whose text changed (what a live
	// region is in the DOM) says nothing there. So every announcement becomes a short-lived element: queue_speech() while anything,
	// push_speech() inside the update (creates and fills them), release_speech() outside it (frees the ones that were heard).
	static constexpr uint64_t speech_hold_ms = 1500;
	static constexpr int MAX_QUEUED_SPEECH = 16;
	void queue_speech(const String &p_text, bool p_assertive);
	bool has_speech() const { return !speech.is_empty(); }
	int push_speech(A11ySink &p_sink, const RID &p_root);
	int release_speech(A11ySink &p_sink, bool p_all = false);

	// ---- Actions (what a screen reader asks for) ----
	void perform_action(NodeId p_node, uint32_t p_generation, int p_action, const Variant &p_data);

	// ---- Audit ----
	Array audit();
};

} // namespace HtmlUI
