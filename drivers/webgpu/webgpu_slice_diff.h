/**************************************************************************/
/*  webgpu_slice_diff.h                                                   */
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

// Finds the part of a frame's write to a persistent buffer that the card does not have yet (task 1214).
//
// The buffer holds two slices that take turns. When a block written this frame equals the same block of the other slice
// (last frame's), and that one equaled what this slice held before (the frame before that), then the card's copy of this
// slice already holds it. An idle canvas or a still scene then uploads nothing, for one compare and no copy of the data.
//
// It relies on the shadow of a slice being what the card has: whoever writes to a slice must flush what was written.
class WebGPUSliceDiff {
public:
	static constexpr uint32_t SLICES = 2;
	static constexpr uint64_t BLOCK = 2048;
	// A gap this small between two changed parts is sent along: one more call costs more than its bytes.
	static constexpr uint64_t MERGE_GAP = 8192;
	static constexpr uint32_t MAX_RANGES = 8;

	struct Range {
		uint64_t begin = 0;
		uint64_t end = 0;
	};

private:
	// All three count bytes from the start of the block.
	struct Block {
		uint16_t sent[SLICES] = {}; // What the card was given of each slice.
		uint16_t same = 0; // What the two slices have in common, on the card too.
	};
	LocalVector<Block> blocks;
	bool open = false; // A slice was handed out and not flushed since.

	static bool _equal(const uint8_t *p_a, const uint8_t *p_b, uint64_t p_size) {
		// By eight bytes: Emscripten's memcmp() goes by four.
		uint64_t i = 0;
		for (; i + 32 <= p_size; i += 32) {
			uint64_t a[4];
			uint64_t b[4];
			memcpy(a, p_a + i, 32);
			memcpy(b, p_b + i, 32);
			if (((a[0] ^ b[0]) | (a[1] ^ b[1]) | (a[2] ^ b[2]) | (a[3] ^ b[3])) != 0) {
				return false;
			}
		}
		return i == p_size || memcmp(p_a + i, p_b + i, p_size - i) == 0;
	}

public:
	// A slice is about to be written. If the one before was never flushed, its shadow may differ from the card's copy.
	void begin() {
		if (open) {
			blocks.clear();
		}
		open = true;
	}

	// p_shadow is the whole buffer, p_slice the one written, [p_begin, p_end) the bytes written in it. Gives the parts to
	// send, relative to the slice, in order. Call it for every flush: it also keeps the books.
	void flush(const uint8_t *p_shadow, uint64_t p_slice_size, uint32_t p_slice, uint64_t p_begin, uint64_t p_end, LocalVector<Range> &r_ranges) {
		open = false;
		r_ranges.clear();
		if (p_end <= p_begin) {
			return;
		}
		const uint32_t last = (p_end - 1) / BLOCK;
		if (blocks.size() <= last) {
			blocks.resize_initialized(last + 1);
		}
		const uint8_t *mine = p_shadow + p_slice * p_slice_size;
		const uint8_t *other = p_shadow + (1 - p_slice) * p_slice_size;
		for (uint32_t i = p_begin / BLOCK; i <= last; i++) {
			const uint64_t start = i * BLOCK;
			const uint64_t from = MAX(p_begin, start);
			const uint64_t to = MIN(p_end, start + BLOCK);
			const uint16_t length = to - start;
			Block &block = blocks[i];
			const bool equal = _equal(mine + from, other + from, to - from);
			if (equal && block.same >= length) {
				continue;
			}
			if (from == start) {
				block.sent[p_slice] = MAX(block.sent[p_slice], length);
				block.same = equal && block.sent[1 - p_slice] >= length ? length : 0;
			} else {
				block.same = 0;
			}
			if (!r_ranges.is_empty() && (from - r_ranges[r_ranges.size() - 1].end <= MERGE_GAP || r_ranges.size() == MAX_RANGES)) {
				r_ranges[r_ranges.size() - 1].end = to;
			} else {
				r_ranges.push_back({ from, to });
			}
		}
	}
};
