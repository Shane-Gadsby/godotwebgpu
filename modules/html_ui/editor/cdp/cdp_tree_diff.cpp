/**************************************************************************/
/*  cdp_tree_diff.cpp                                                     */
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

#include "cdp_tree_diff.h"

#include "core/templates/local_vector.h"

namespace HtmlUI {

static constexpr int64_t MAX_LCS_CELLS = 250000; // The middle of a child list is matched in order when it is no bigger than this many pairs.

static _FORCE_INLINE_ uint64_t _mix(uint64_t p_hash, uint64_t p_value) {
	p_hash ^= p_value + 0x9e3779b97f4a7c15ULL + (p_hash << 6) + (p_hash >> 2);
	return p_hash * 0x100000001b3ULL;
}

void CdpTreeDiff::listed_children(const Vector<CdpNodeSnapshot> &p_tree, NodeId p_node, Vector<NodeId> &r_children) {
	r_children.clear();
	if (p_node >= (NodeId)p_tree.size()) {
		return;
	}
	int guard = 0;
	for (NodeId c = p_tree[p_node].first_child; c != INVALID_NODE && c < (NodeId)p_tree.size() && guard < p_tree.size(); c = p_tree[c].next, guard++) {
		if (p_tree[c].alive && p_tree[c].listed) {
			r_children.push_back(c);
		}
	}
}

bool CdpTreeDiff::same_shape(const Vector<CdpNodeSnapshot> &p_old, const Vector<CdpNodeSnapshot> &p_new) {
	if (p_old.size() != p_new.size()) {
		return false;
	}
	for (int i = 0; i < p_old.size(); i++) {
		const CdpNodeSnapshot &a = p_old[i], &b = p_new[i];
		if (a.alive != b.alive || a.listed != b.listed || a.type != b.type || a.internal != b.internal || a.tag != b.tag || a.parent != b.parent || a.next != b.next) {
			return false;
		}
	}
	return true;
}

namespace {

// The listed nodes of a tree in document order, parents first.
void _preorder(const Vector<CdpNodeSnapshot> &p_tree, LocalVector<NodeId> &r_order) {
	r_order.clear();
	if (p_tree.is_empty()) {
		return;
	}
	LocalVector<NodeId> stack;
	stack.push_back(0);
	Vector<NodeId> children;
	while (!stack.is_empty() && r_order.size() <= (uint32_t)p_tree.size()) {
		const NodeId n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		r_order.push_back(n);
		CdpTreeDiff::listed_children(p_tree, n, children);
		for (int i = children.size() - 1; i >= 0; i--) {
			stack.push_back(children[i]);
		}
	}
}

// What a node is, and with it everything under it: equal hashes mean an unchanged subtree (confirmed field by field when it is matched).
void _hash_tree(const Vector<CdpNodeSnapshot> &p_tree, const LocalVector<NodeId> &p_order, Vector<uint64_t> &r_hash) {
	r_hash.resize(p_tree.size());
	r_hash.fill(0);
	Vector<NodeId> children;
	for (int k = (int)p_order.size() - 1; k >= 0; k--) {
		const NodeId n = p_order[k];
		const CdpNodeSnapshot &node = p_tree[n];
		uint64_t h = _mix(0xcbf29ce484222325ULL, node.type);
		h = _mix(h, String(node.tag).hash());
		h = _mix(h, node.text.hash());
		for (const String &s : node.attributes) {
			h = _mix(h, s.hash());
		}
		h = _mix(h, node.attributes.size());
		CdpTreeDiff::listed_children(p_tree, n, children);
		for (NodeId c : children) {
			h = _mix(h, r_hash[c]);
		}
		h = _mix(h, children.size());
		r_hash.write[n] = h;
	}
}

bool _weak_equal(const CdpNodeSnapshot &p_a, const CdpNodeSnapshot &p_b) {
	return p_a.type == p_b.type && p_a.tag == p_b.tag;
}

bool _strong_equal(const CdpNodeSnapshot &p_a, const CdpNodeSnapshot &p_b) {
	if (!_weak_equal(p_a, p_b) || p_a.text != p_b.text || p_a.attributes.size() != p_b.attributes.size()) {
		return false;
	}
	for (int i = 0; i < p_a.attributes.size(); i++) {
		if (p_a.attributes[i] != p_b.attributes[i]) {
			return false;
		}
	}
	return true;
}

} // namespace

namespace {

typedef bool (*NodeEqual)(const CdpNodeSnapshot &, const CdpNodeSnapshot &);

// The value of an element's id attribute, empty when it has none.
String _id_of(const CdpNodeSnapshot &p_node) {
	for (int i = 0; i + 1 < p_node.attributes.size(); i += 2) {
		if (p_node.attributes[i] == "id") {
			return p_node.attributes[i + 1];
		}
	}
	return String();
}

bool _same_element(const CdpNodeSnapshot &p_a, const CdpNodeSnapshot &p_b) {
	return _weak_equal(p_a, p_b) && _id_of(p_a) == _id_of(p_b);
}

// The longest common subsequence of p_old_children[p_old_begin, +p_old_count) and the same of the new ones, by p_equal: the positions of the
// pairs, relative to the start of each range, in order. Nothing is paired when the two ranges together are too big to compare.
void _longest_common(const Vector<CdpNodeSnapshot> &p_old, const Vector<CdpNodeSnapshot> &p_new, const Vector<NodeId> &p_old_children, const Vector<NodeId> &p_new_children, int p_old_begin, int p_old_count, int p_new_begin, int p_new_count, NodeEqual p_equal, Vector<int> &r_a, Vector<int> &r_b) {
	r_a.clear();
	r_b.clear();
	if (p_old_count <= 0 || p_new_count <= 0 || (int64_t)p_old_count * p_new_count > MAX_LCS_CELLS) {
		return;
	}
	const int w = p_new_count + 1;
	Vector<int> table;
	table.resize((p_old_count + 1) * w);
	table.fill(0);
	int *t = table.ptrw();
	for (int a = p_old_count - 1; a >= 0; a--) {
		for (int b = p_new_count - 1; b >= 0; b--) {
			if (p_equal(p_old[p_old_children[p_old_begin + a]], p_new[p_new_children[p_new_begin + b]])) {
				t[a * w + b] = t[(a + 1) * w + b + 1] + 1;
			} else {
				t[a * w + b] = MAX(t[(a + 1) * w + b], t[a * w + b + 1]);
			}
		}
	}
	int a = 0, b = 0;
	while (a < p_old_count && b < p_new_count) {
		if (p_equal(p_old[p_old_children[p_old_begin + a]], p_new[p_new_children[p_new_begin + b]])) {
			r_a.push_back(a);
			r_b.push_back(b);
			a++;
			b++;
		} else if (t[(a + 1) * w + b] >= t[a * w + b + 1]) {
			a++;
		} else {
			b++;
		}
	}
}

} // namespace

void CdpTreeDiff::compute(const Vector<CdpNodeSnapshot> &p_old, const Vector<CdpNodeSnapshot> &p_new) {
	ok = false;
	old_of_new.resize(p_new.size());
	old_of_new.fill(INVALID_NODE);
	new_of_old.resize(p_old.size());
	new_of_old.fill(INVALID_NODE);
	if (p_old.is_empty() || p_new.is_empty() || p_old[0].type != NODE_DOCUMENT || p_new[0].type != NODE_DOCUMENT) {
		return;
	}
	LocalVector<NodeId> old_order, new_order;
	_preorder(p_old, old_order);
	_preorder(p_new, new_order);
	Vector<uint64_t> old_hash, new_hash;
	_hash_tree(p_old, old_order, old_hash);
	_hash_tree(p_new, new_order, new_hash);

	bool collision = false;
	const auto pair = [&](NodeId p_o, NodeId p_n) {
		new_of_old.write[p_o] = p_n;
		old_of_new.write[p_n] = p_o;
	};
	// Subtrees with the same hash are the same subtree: matched node for node, which is checked as it goes.
	const auto match_equal = [&](NodeId p_o, NodeId p_n) {
		LocalVector<NodeId> stack_o, stack_n;
		stack_o.push_back(p_o);
		stack_n.push_back(p_n);
		Vector<NodeId> co, cn;
		while (!stack_o.is_empty()) {
			const NodeId o = stack_o[stack_o.size() - 1], n = stack_n[stack_n.size() - 1];
			stack_o.resize(stack_o.size() - 1);
			stack_n.resize(stack_n.size() - 1);
			if (!_strong_equal(p_old[o], p_new[n])) {
				collision = true;
				return;
			}
			pair(o, n);
			listed_children(p_old, o, co);
			listed_children(p_new, n, cn);
			if (co.size() != cn.size()) {
				collision = true;
				return;
			}
			for (int i = 0; i < co.size(); i++) {
				stack_o.push_back(co[i]);
				stack_n.push_back(cn[i]);
			}
		}
	};

	LocalVector<NodeId> work_o, work_n;
	pair(0, 0);
	work_o.push_back(0);
	work_n.push_back(0);
	Vector<NodeId> lo, ln;
	while (!work_o.is_empty() && !collision) {
		const NodeId o = work_o[work_o.size() - 1], n = work_n[work_n.size() - 1];
		work_o.resize(work_o.size() - 1);
		work_n.resize(work_n.size() - 1);
		listed_children(p_old, o, lo);
		listed_children(p_new, n, ln);
		int head = 0;
		while (head < lo.size() && head < ln.size() && old_hash[lo[head]] == new_hash[ln[head]]) {
			match_equal(lo[head], ln[head]);
			head++;
		}
		int tail = 0;
		while (tail < lo.size() - head && tail < ln.size() - head && old_hash[lo[lo.size() - 1 - tail]] == new_hash[ln[ln.size() - 1 - tail]]) {
			match_equal(lo[lo.size() - 1 - tail], ln[ln.size() - 1 - tail]);
			tail++;
		}
		const int mo = lo.size() - head - tail, mn = ln.size() - head - tail;
		if (mo <= 0 || mn <= 0 || (int64_t)mo * mn > MAX_LCS_CELLS) {
			continue; // Nothing in the middle on one side (a pure insertion or removal), or too much to match: the rest is new and gone.
		}
		// The longest run of nodes that are the same element (the same name and id attribute; text and comments of the same kind) in the same
		// order; then, between the nodes that matched, the elements of the same name that are left, so a changed id is a changed attribute and
		// not a node that went and another that came.
		Vector<int> pairs_a, pairs_b; // The matched positions in the middle, in order.
		_longest_common(p_old, p_new, lo, ln, head, mo, head, mn, _same_element, pairs_a, pairs_b);
		LocalVector<NodeId> matched_o, matched_n;
		int prev_a = -1, prev_b = -1;
		for (int k = 0; k <= pairs_a.size(); k++) {
			const int next_a = k < pairs_a.size() ? pairs_a[k] : mo, next_b = k < pairs_b.size() ? pairs_b[k] : mn;
			if (next_a - prev_a > 1 && next_b - prev_b > 1) {
				Vector<int> gap_a, gap_b;
				_longest_common(p_old, p_new, lo, ln, head + prev_a + 1, next_a - prev_a - 1, head + prev_b + 1, next_b - prev_b - 1, _weak_equal, gap_a, gap_b);
				for (int g = 0; g < gap_a.size(); g++) {
					matched_o.push_back(lo[head + prev_a + 1 + gap_a[g]]);
					matched_n.push_back(ln[head + prev_b + 1 + gap_b[g]]);
				}
			}
			if (k < pairs_a.size()) {
				matched_o.push_back(lo[head + pairs_a[k]]);
				matched_n.push_back(ln[head + pairs_b[k]]);
			}
			prev_a = next_a;
			prev_b = next_b;
		}
		for (uint32_t k = 0; k < matched_o.size(); k++) {
			pair(matched_o[k], matched_n[k]);
			work_o.push_back(matched_o[k]);
			work_n.push_back(matched_n[k]);
		}
	}
	if (collision) {
		return;
	}

	// The invariants the changes rest on: a matched node is the same kind of node, under the node its old one was under, in the same order
	// among the others that were matched.
	Vector<int> old_index;
	old_index.resize(p_old.size());
	old_index.fill(-1);
	Vector<NodeId> children;
	for (NodeId n : old_order) {
		listed_children(p_old, n, children);
		for (int i = 0; i < children.size(); i++) {
			old_index.write[children[i]] = i;
		}
	}
	for (NodeId p : new_order) {
		const NodeId op = old_of_new[p];
		if (op == INVALID_NODE) {
			continue;
		}
		if (!_weak_equal(p_old[op], p_new[p])) {
			return;
		}
		listed_children(p_new, p, children);
		int last = -1;
		for (NodeId c : children) {
			const NodeId oc = old_of_new[c];
			if (oc == INVALID_NODE) {
				continue;
			}
			if (p_old[oc].parent != op || old_index[oc] <= last) {
				return;
			}
			last = old_index[oc];
		}
	}
	ok = true;
}

void CdpTreeDiff::compute_same_document(const Vector<CdpNodeSnapshot> &p_old, const Vector<CdpNodeSnapshot> &p_new) {
	old_of_new.clear();
	new_of_old.clear();
	old_of_new.resize(p_new.size());
	new_of_old.resize(p_old.size());
	old_of_new.fill(INVALID_NODE);
	new_of_old.fill(INVALID_NODE);
	ok = !p_old.is_empty() && !p_new.is_empty();
	if (!ok) {
		return;
	}
	old_of_new.write[0] = 0;
	new_of_old.write[0] = 0;
	LocalVector<NodeId> stack;
	stack.push_back(0);
	Vector<NodeId> old_children, new_children;
	HashMap<NodeId, int> old_place;
	while (!stack.is_empty()) {
		const NodeId n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		listed_children(p_old, n, old_children);
		listed_children(p_new, n, new_children);
		old_place.clear();
		for (int i = 0; i < old_children.size(); i++) {
			old_place[old_children[i]] = i;
		}
		// The new children that were children before, and the longest run of them that is still in the old order (patience sorting).
		LocalVector<NodeId> nodes;
		LocalVector<int> places, previous, tails;
		for (NodeId c : new_children) {
			HashMap<NodeId, int>::ConstIterator it = old_place.find(c);
			if (!it || p_old[c].generation != p_new[c].generation || p_old[c].type != p_new[c].type || p_old[c].tag != p_new[c].tag) {
				continue;
			}
			const int at = nodes.size();
			nodes.push_back(c);
			places.push_back(it->value);
			uint32_t low = 0, high = tails.size();
			while (low < high) {
				const uint32_t middle = (low + high) / 2;
				if (places[tails[middle]] < it->value) {
					low = middle + 1;
				} else {
					high = middle;
				}
			}
			previous.push_back(low > 0 ? tails[low - 1] : -1);
			if (low == tails.size()) {
				tails.push_back(at);
			} else {
				tails[low] = at;
			}
		}
		for (int at = tails.is_empty() ? -1 : tails[tails.size() - 1]; at >= 0; at = previous[at]) {
			old_of_new.write[nodes[at]] = nodes[at];
			new_of_old.write[nodes[at]] = nodes[at];
			stack.push_back(nodes[at]);
		}
	}
}

} // namespace HtmlUI
