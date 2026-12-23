/**************************************************************************/
/*  node_box_map.h                                                        */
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

#include "core/templates/local_vector.h"

namespace HtmlUI {

typedef uint32_t BoxId;

// The principal box of each element and text node that generated one (LayoutTree::node_to_box). A NodeId is an index into the DOM's node
// array, so this is an array by node id (4 bytes a node, no heap block per entry, one load a look-up) with the calls of the HashMap it
// replaced: find (an iterator that is false when there is none), getptr, has, get, [], erase, remove, clear, is_empty and iteration (in
// order of node id, where the HashMap's was in order of insertion: nothing relies on either).
class NodeBoxMap {
public:
	static constexpr BoxId NONE = UINT32_MAX; // the same value as INVALID_BOX (layout_tree.h)

	struct Pair {
		NodeId key = INVALID_NODE;
		BoxId value = NONE;
	};

	// Points at one node's entry, or at none (false). `it->value` and `it->key` are what the code reads.
	class ConstIterator {
		friend class NodeBoxMap;
		const NodeBoxMap *map = nullptr;
		uint32_t index = 0;
		Pair pair;

		void settle() {
			while (map && index < map->slots.size() && map->slots[index] == NONE) {
				index++;
			}
			if (map && index < map->slots.size()) {
				pair.key = index;
				pair.value = map->slots[index];
			} else {
				map = nullptr;
			}
		}

	public:
		ConstIterator() {}
		ConstIterator(const NodeBoxMap *p_map, uint32_t p_index) :
				map(p_map), index(p_index) { settle(); }
		_FORCE_INLINE_ operator bool() const { return map != nullptr; }
		_FORCE_INLINE_ const Pair *operator->() const { return &pair; }
		_FORCE_INLINE_ const Pair &operator*() const { return pair; }
		ConstIterator &operator++() {
			index++;
			settle();
			return *this;
		}
		bool operator==(const ConstIterator &p_other) const { return map == p_other.map && (map == nullptr || index == p_other.index); }
		bool operator!=(const ConstIterator &p_other) const { return !(*this == p_other); }
	};
	typedef ConstIterator Iterator;

private:
	LocalVector<BoxId> slots; // by NodeId; NONE: no entry
	uint32_t live = 0;

public:
	_FORCE_INLINE_ bool has(NodeId p_node) const { return p_node < slots.size() && slots[p_node] != NONE; }
	_FORCE_INLINE_ const BoxId *getptr(NodeId p_node) const { return has(p_node) ? &slots[p_node] : nullptr; }
	_FORCE_INLINE_ BoxId *getptr(NodeId p_node) { return has(p_node) ? &slots[p_node] : nullptr; }
	_FORCE_INLINE_ ConstIterator find(NodeId p_node) const { return has(p_node) ? ConstIterator(this, p_node) : ConstIterator(); }
	const BoxId &get(NodeId p_node) const {
		CRASH_COND_MSG(!has(p_node), "NodeBoxMap::get(): the node has no entry.");
		return slots[p_node];
	}
	const BoxId &operator[](NodeId p_node) const { return get(p_node); }
	// As the HashMap's: an entry that is not there is made (with box 0) and returned to be written.
	BoxId &operator[](NodeId p_node) {
		if (p_node >= slots.size()) {
			const uint32_t old_size = slots.size();
			const uint32_t wanted = p_node + 1;
			if (wanted > slots.get_capacity()) {
				slots.reserve(MAX(wanted, old_size * 2));
			}
			slots.resize(wanted);
			for (uint32_t i = old_size; i < wanted; i++) {
				slots[i] = NONE;
			}
		}
		if (slots[p_node] == NONE) {
			slots[p_node] = 0;
			live++;
		}
		return slots[p_node];
	}
	// Writing through [] is the way in; this is for a box that is known (it does not make the 0 entry first).
	void set(NodeId p_node, BoxId p_box) { (*this)[p_node] = p_box; }
	bool erase(NodeId p_node) {
		if (!has(p_node)) {
			return false;
		}
		slots[p_node] = NONE;
		live--;
		return true;
	}
	void remove(const ConstIterator &p_it) {
		if (p_it) {
			erase(p_it->key);
		}
	}
	void clear() {
		slots.clear(); // the capacity stays: the next build fills the same range
		live = 0;
	}
	_FORCE_INLINE_ bool is_empty() const { return live == 0; }
	_FORCE_INLINE_ uint32_t size() const { return live; }
	ConstIterator begin() const { return ConstIterator(this, 0); }
	ConstIterator end() const { return ConstIterator(); }
};

} // namespace HtmlUI
