/**************************************************************************/
/*  cdp_tree_diff.h                                                       */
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

#include "../../dom/html_dom.h"

#include "core/string/ustring.h"
#include "core/templates/vector.h"

// What a DevTools client was last told of the page's tree, kept as plain data, and the match between that tree and the one the page has
// after a reload (DESIGN.md, "Chrome DevTools", "Structural changes"). The page's DOM is parsed again from the source on every change, so
// its node ids start over; the match says which node of the new tree is which node of the old one, and the protocol ids follow it, so a
// client keeps its open nodes and its selection through an edit that adds, removes or changes elements.

namespace HtmlUI {

struct CdpNodeSnapshot {
	bool alive = false;
	bool listed = false; // The node is in the tree the clients are sent.
	uint8_t type = 0;
	uint32_t generation = 0; // Dom's: another node in the same place has another.
	bool internal = false;
	StringName tag;
	NodeId parent = INVALID_NODE;
	NodeId first_child = INVALID_NODE;
	NodeId next = INVALID_NODE;
	String text; // Text and comment nodes.
	Vector<String> attributes; // name, value, name, value ... without the editor's mark.
};

class CdpTreeDiff {
public:
	// A node of the new tree that is a node of the old one, and the other way round; INVALID_NODE for a node that is new, or gone.
	Vector<NodeId> old_of_new;
	Vector<NodeId> new_of_old;
	// False when the trees cannot be told apart safely (a hash collision, or the match broke an invariant): the client is sent a new document.
	bool ok = false;

	// Whether the two trees have the same shape: the same nodes in the same places (attributes and text may differ).
	static bool same_shape(const Vector<CdpNodeSnapshot> &p_old, const Vector<CdpNodeSnapshot> &p_new);

	// Matches the listed nodes of the two trees. The document nodes (id 0) are the same node. Siblings that are unchanged at both ends of a
	// child list are matched first, subtree by subtree; what is left in the middle is matched by element name in order (the longest common
	// run), and what does not match is new or gone. Matched nodes keep their order, so the changes are removals, insertions and changes
	// of attributes and text, in that order, and nothing moves.
	void compute(const Vector<CdpNodeSnapshot> &p_old, const Vector<CdpNodeSnapshot> &p_new);

	// The match of two readings of one document that lives on: a node is the same node while its place in the arena and its generation are.
	// A node that went to another parent, or to another place among its siblings, is gone from the one and new in the other.
	void compute_same_document(const Vector<CdpNodeSnapshot> &p_old, const Vector<CdpNodeSnapshot> &p_new);

	// The listed children of a node in tree order.
	static void listed_children(const Vector<CdpNodeSnapshot> &p_tree, NodeId p_node, Vector<NodeId> &r_children);
};

} // namespace HtmlUI
