/**************************************************************************/
/*  cow_sharded_map.h                                                     */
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

#include "core/os/memory.h"
#include "core/templates/hash_map.h"
#include "core/templates/safe_refcount.h"

namespace HtmlUI {

// A hash map whose copy is cheap: the entries live in SHARD_COUNT shards (picked by the key's hash), a copy shares every shard, and a
// write copies the one shard it touches (when another copy still holds it). A snapshot of the project index is made for each change
// and changes touch a few names, so copying the whole table for each of them (9,000 custom properties: about 3 ms) became copying a few
// shards. Reads never copy. A copy and its original may be read and written on different threads as long as one thread at a time
// writes any one copy (the shards are reference counted; a shard is only changed by the copy that holds it alone).
template <typename K, typename V, int SHARD_COUNT = 1024>
class CowShardedMap {
	static_assert((SHARD_COUNT & (SHARD_COUNT - 1)) == 0, "The shard count is a power of two.");

	struct Shard {
		SafeRefCount refs; // Copies of the map that hold this shard.
		HashMap<K, V> map;
		Shard() { refs.init(1); }
	};

	Shard *shards[SHARD_COUNT];

	static int _shard_of(const K &p_key) {
		const uint32_t h = HashMapHasherDefault::hash(p_key);
		return int((h ^ (h >> 15)) & uint32_t(SHARD_COUNT - 1));
	}

	static void _release(Shard *p_shard) {
		if (p_shard && p_shard->refs.unref()) {
			memdelete(p_shard);
		}
	}

	// The shard of a key for writing: made when there is none, copied when another map holds it.
	Shard *_writable(int p_index) {
		Shard *s = shards[p_index];
		if (!s) {
			s = memnew(Shard);
			shards[p_index] = s;
		} else if (s->refs.get() > 1) {
			Shard *copy = memnew(Shard);
			copy->map = s->map;
			_release(s);
			shards[p_index] = copy;
			s = copy;
		}
		return s;
	}

public:
	CowShardedMap() {
		for (int i = 0; i < SHARD_COUNT; i++) {
			shards[i] = nullptr;
		}
	}
	CowShardedMap(const CowShardedMap &p_other) {
		for (int i = 0; i < SHARD_COUNT; i++) {
			shards[i] = p_other.shards[i];
			if (shards[i]) {
				shards[i]->refs.ref();
			}
		}
	}
	CowShardedMap &operator=(const CowShardedMap &p_other) {
		if (this == &p_other) {
			return *this;
		}
		for (int i = 0; i < SHARD_COUNT; i++) {
			Shard *incoming = p_other.shards[i];
			if (incoming) {
				incoming->refs.ref();
			}
			_release(shards[i]);
			shards[i] = incoming;
		}
		return *this;
	}
	~CowShardedMap() { clear(); }

	void clear() {
		for (int i = 0; i < SHARD_COUNT; i++) {
			_release(shards[i]);
			shards[i] = nullptr;
		}
	}

	const V *getptr(const K &p_key) const {
		const Shard *s = shards[_shard_of(p_key)];
		return s ? s->map.getptr(p_key) : nullptr;
	}
	bool has(const K &p_key) const { return getptr(p_key) != nullptr; }

	// The value of a key, made (default constructed) when there is none. The reference is good until the next write to the map.
	V &get_or_add(const K &p_key) {
		Shard *s = _writable(_shard_of(p_key));
		return s->map[p_key];
	}
	// The value of a key for writing, null when there is none.
	V *getptr_for_write(const K &p_key) {
		const int i = _shard_of(p_key);
		if (!shards[i] || !shards[i]->map.has(p_key)) {
			return nullptr;
		}
		return _writable(i)->map.getptr(p_key);
	}
	void erase(const K &p_key) {
		const int i = _shard_of(p_key);
		if (!shards[i] || !shards[i]->map.has(p_key)) {
			return;
		}
		_writable(i)->map.erase(p_key);
	}

	// Calls p_function(key, value) for every entry, in no particular order.
	template <typename F>
	void for_each(F p_function) const {
		for (int i = 0; i < SHARD_COUNT; i++) {
			if (!shards[i]) {
				continue;
			}
			for (const KeyValue<K, V> &kv : shards[i]->map) {
				p_function(kv.key, kv.value);
			}
		}
	}
	int size() const {
		int n = 0;
		for (int i = 0; i < SHARD_COUNT; i++) {
			n += shards[i] ? int(shards[i]->map.size()) : 0;
		}
		return n;
	}
	bool is_empty() const {
		for (int i = 0; i < SHARD_COUNT; i++) {
			if (shards[i] && !shards[i]->map.is_empty()) {
				return false;
			}
		}
		return true;
	}
};

} // namespace HtmlUI
