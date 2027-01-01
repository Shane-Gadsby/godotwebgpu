/**************************************************************************/
/*  metahuman_strand_ranges.h                                             */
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
#include "core/typedefs.h"

// Which points of the strand pass's geometry buffer are taken, so that a groom that arrives is written beside the
// others and one that goes leaves its room to the next. First fit; free runs that touch are one run.
class MetaHumanStrandRanges {
public:
	struct Run {
		uint32_t begin = 0;
		uint32_t count = 0;
	};

private:
	uint32_t capacity = 0;
	LocalVector<Run> free_runs; // In order.

public:
	uint32_t get_capacity() const { return capacity; }

	// The first of p_count points, or UINT32_MAX when no run has room.
	uint32_t allocate(uint32_t p_count) {
		for (uint32_t i = 0; i < free_runs.size(); i++) {
			Run &run = free_runs[i];
			if (run.count < p_count) {
				continue;
			}
			const uint32_t begin = run.begin;
			run.begin += p_count;
			run.count -= p_count;
			if (run.count == 0) {
				free_runs.remove_at(i);
			}
			return begin;
		}
		return UINT32_MAX;
	}

	void release(uint32_t p_begin, uint32_t p_count) {
		if (p_count == 0) {
			return;
		}
		uint32_t at = 0;
		while (at < free_runs.size() && free_runs[at].begin < p_begin) {
			at++;
		}
		free_runs.insert(at, { p_begin, p_count });
		if (at + 1 < free_runs.size() && p_begin + p_count == free_runs[at + 1].begin) {
			free_runs[at].count += free_runs[at + 1].count;
			free_runs.remove_at(at + 1);
		}
		if (at > 0 && free_runs[at - 1].begin + free_runs[at - 1].count == p_begin) {
			free_runs[at - 1].count += free_runs[at].count;
			free_runs.remove_at(at);
		}
	}

	// More room, at the end.
	void grow(uint32_t p_capacity) {
		if (p_capacity > capacity) {
			const uint32_t begin = capacity;
			capacity = p_capacity;
			release(begin, p_capacity - begin);
		}
	}

	// The free run that ends where the buffer does, which growing makes longer.
	uint32_t get_free_at_end() const {
		if (free_runs.is_empty()) {
			return 0;
		}
		const Run &last = free_runs[free_runs.size() - 1];
		return last.begin + last.count == capacity ? last.count : 0;
	}

	void clear() {
		capacity = 0;
		free_runs.clear();
	}
};
