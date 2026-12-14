/**************************************************************************/
/*  virtual_geometry_ranges.h                                             */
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

#include "core/templates/local_vector.h"

// The vertex pool of virtual geometry (TASKS.md 2.72, phase 3f) hands each resident page a run of vertices as long as the page
// needs, not a fixed slot. This is the allocator of those runs: a free list of ranges kept sorted by offset and never
// adjacent (a freed range joins its neighbours at once), best fit with the lowest offset breaking ties. It knows nothing of
// the GPU; the pool copies the data where it says. Everything is in vertices.
class VirtualGeometryRanges {
public:
	static constexpr uint32_t NONE = 0xffffffffu;

	struct Range {
		uint32_t offset = 0;
		uint32_t size = 0;
	};

private:
	LocalVector<Range> free_list;
	uint32_t capacity = 0;
	uint32_t free_total = 0;

	// The first free range that starts at or after p_offset (the list's size when there is none).
	uint32_t _lower_bound(uint32_t p_offset) const {
		uint32_t lo = 0;
		uint32_t hi = free_list.size();
		while (lo < hi) {
			const uint32_t mid = (lo + hi) / 2;
			if (free_list[mid].offset < p_offset) {
				lo = mid + 1;
			} else {
				hi = mid;
			}
		}
		return lo;
	}

public:
	void reset(uint32_t p_capacity) {
		free_list.clear();
		capacity = p_capacity;
		free_total = p_capacity;
		if (p_capacity) {
			free_list.push_back({ 0, p_capacity });
		}
	}

	uint32_t get_capacity() const { return capacity; }
	uint32_t get_free_total() const { return free_total; }
	uint32_t get_used() const { return capacity - free_total; }
	uint32_t get_free_range_count() const { return free_list.size(); }
	const LocalVector<Range> &get_free_ranges() const { return free_list; }

	uint32_t get_largest_free() const {
		uint32_t best = 0;
		for (const Range &r : free_list) {
			best = MAX(best, r.size);
		}
		return best;
	}

	// The offset of a run of p_size vertices, or NONE when no free range is that long.
	uint32_t allocate(uint32_t p_size) {
		if (p_size == 0) {
			return 0;
		}
		uint32_t best = NONE;
		for (uint32_t i = 0; i < free_list.size(); i++) {
			const uint32_t size = free_list[i].size;
			if (size >= p_size && (best == NONE || size < free_list[best].size)) {
				best = i;
				if (size == p_size) {
					break;
				}
			}
		}
		if (best == NONE) {
			return NONE;
		}
		const uint32_t offset = free_list[best].offset;
		if (free_list[best].size == p_size) {
			free_list.remove_at(best);
		} else {
			free_list[best].offset += p_size;
			free_list[best].size -= p_size;
		}
		free_total -= p_size;
		return offset;
	}

	// Gives a run back. False (and nothing changes) when it is not inside the capacity or overlaps a free range, which is a
	// double free.
	bool release(uint32_t p_offset, uint32_t p_size) {
		if (p_size == 0) {
			return true;
		}
		if ((uint64_t)p_offset + p_size > capacity) {
			return false;
		}
		const uint32_t next = _lower_bound(p_offset);
		const bool joins_next = next < free_list.size() && free_list[next].offset == p_offset + p_size;
		const bool joins_prev = next > 0 && free_list[next - 1].offset + free_list[next - 1].size == p_offset;
		if (next < free_list.size() && free_list[next].offset < p_offset + p_size) {
			return false;
		}
		if (next > 0 && free_list[next - 1].offset + free_list[next - 1].size > p_offset) {
			return false;
		}
		if (joins_prev && joins_next) {
			free_list[next - 1].size += p_size + free_list[next].size;
			free_list.remove_at(next);
		} else if (joins_prev) {
			free_list[next - 1].size += p_size;
		} else if (joins_next) {
			free_list[next].offset = p_offset;
			free_list[next].size += p_size;
		} else {
			free_list.insert(next, { p_offset, p_size });
		}
		free_total += p_size;
		return true;
	}

	// The length of the free run that giving back [p_offset, p_offset + p_size) would make (the run joined with the free
	// ranges on either side of it). Nothing changes: the pool asks it of each page it might evict.
	uint32_t get_run_if_released(uint32_t p_offset, uint32_t p_size) const {
		const uint32_t next = _lower_bound(p_offset);
		uint32_t run = p_size;
		if (next < free_list.size() && free_list[next].offset == p_offset + p_size) {
			run += free_list[next].size;
		}
		if (next > 0 && free_list[next - 1].offset + free_list[next - 1].size == p_offset) {
			run += free_list[next - 1].size;
		}
		return run;
	}

	// The pool's vertex buffers were made longer: the new vertices are free (and join the free range at the end).
	void grow(uint32_t p_capacity) {
		if (p_capacity <= capacity) {
			return;
		}
		const uint32_t old = capacity;
		capacity = p_capacity;
		free_total += p_capacity - old;
		if (!free_list.is_empty() && free_list[free_list.size() - 1].offset + free_list[free_list.size() - 1].size == old) {
			free_list[free_list.size() - 1].size += p_capacity - old;
		} else {
			free_list.push_back({ old, p_capacity - old });
		}
	}

	// A consistency check for tests: sorted, inside the capacity, never adjacent or overlapping, and adding up.
	bool is_consistent() const {
		uint64_t total = 0;
		for (uint32_t i = 0; i < free_list.size(); i++) {
			const Range &r = free_list[i];
			if (r.size == 0 || (uint64_t)r.offset + r.size > capacity) {
				return false;
			}
			if (i > 0 && free_list[i - 1].offset + free_list[i - 1].size >= r.offset) {
				return false;
			}
			total += r.size;
		}
		return total == free_total;
	}
};
