/**************************************************************************/
/*  test_webgpu_slice_diff.cpp                                            */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_webgpu_slice_diff)

#include "core/math/random_pcg.h"
#include "drivers/webgpu/webgpu_slice_diff.h"

namespace TestWebGPUSliceDiff {

static constexpr uint64_t SLICE = 65536;

// A buffer of two slices and what the card has of it.
struct Buffer {
	LocalVector<uint8_t> shadow;
	LocalVector<uint8_t> card;
	WebGPUSliceDiff diff;
	LocalVector<WebGPUSliceDiff::Range> ranges;
	uint32_t slice = 0;

	Buffer() {
		// Not cleared memory: the two sides start out different.
		shadow.resize(SLICE * 2);
		card.resize(SLICE * 2);
		memset(shadow.ptr(), 0xAA, SLICE * 2);
		memset(card.ptr(), 0x55, SLICE * 2);
	}

	uint8_t *advance() {
		slice = 1 - slice;
		diff.begin();
		return shadow.ptr() + slice * SLICE;
	}

	uint64_t flush(uint64_t p_begin, uint64_t p_end) {
		diff.flush(shadow.ptr(), SLICE, slice, p_begin, p_end, ranges);
		uint64_t sent = 0;
		for (const WebGPUSliceDiff::Range &range : ranges) {
			memcpy(card.ptr() + slice * SLICE + range.begin, shadow.ptr() + slice * SLICE + range.begin, range.end - range.begin);
			sent += range.end - range.begin;
		}
		return sent;
	}

	bool is_current(uint64_t p_begin, uint64_t p_end) const {
		return memcmp(card.ptr() + slice * SLICE + p_begin, shadow.ptr() + slice * SLICE + p_begin, p_end - p_begin) == 0;
	}
};

TEST_CASE("[WebGPU] A persistent buffer that is written the same again uploads nothing") {
	Buffer buffer;
	const uint64_t size = 24000; // Not a whole number of blocks.
	uint64_t sent[6];
	for (uint64_t &frame : sent) {
		memset(buffer.advance(), 7, size);
		frame = buffer.flush(0, size);
		CHECK(buffer.is_current(0, size));
	}
	CHECK(sent[0] == size);
	CHECK(sent[1] == size);
	for (int i = 2; i < 6; i++) {
		CHECK(sent[i] == 0);
	}

	SUBCASE("One changed value sends its own block, to both slices") {
		for (int i = 0; i < 4; i++) {
			uint8_t *data = buffer.advance();
			memset(data, 7, size);
			data[9000] = 8;
			CHECK(buffer.flush(0, size) == (i < 2 ? WebGPUSliceDiff::BLOCK : 0));
			CHECK(buffer.is_current(0, size));
		}
	}

	SUBCASE("A slice written and never flushed makes the next ones whole") {
		memset(buffer.advance(), 9, size);
		for (int i = 0; i < 3; i++) {
			memset(buffer.advance(), 7, size);
			CHECK(buffer.flush(0, size) == (i < 2 ? size : 0));
			CHECK(buffer.is_current(0, size));
		}
	}

	SUBCASE("What was written and never flushed is no proof that the card has it") {
		memset(buffer.advance(), 9, size);
		for (int i = 0; i < 3; i++) {
			memset(buffer.advance(), 9, size);
			buffer.flush(0, size);
			CHECK(buffer.is_current(0, size));
		}
	}
}

TEST_CASE("[WebGPU] A persistent buffer whose new memory already looks right is still uploaded") {
	Buffer buffer;
	for (int i = 0; i < 4; i++) {
		memset(buffer.advance(), 0xAA, 10000); // What the shadow holds from the start, and the card does not.
		CHECK(buffer.flush(0, 10000) == (i < 2 ? 10000 : 0));
		CHECK(buffer.is_current(0, 10000));
	}
}

TEST_CASE("[WebGPU] The card always has what was flushed of a persistent buffer") {
	RandomPCG random(1214);
	Buffer buffer;
	LocalVector<uint8_t> scene;
	scene.resize_initialized(SLICE);
	bool all_current = true;
	uint64_t written = 0;
	uint64_t sent = 0;
	for (int frame = 0; frame < 20000; frame++) {
		// Few values, so that blocks often go back to what they were.
		const int edits = random.rand(4) == 0 ? random.rand(12) : 0;
		for (int i = 0; i < edits; i++) {
			scene[random.rand(SLICE)] = random.rand(2);
		}
		uint8_t *data = buffer.advance();
		if (random.rand(50) == 0) {
			// Written and never flushed: what the next frame may well write too.
			scene[random.rand(SLICE)] = random.rand(2);
			memcpy(data, scene.ptr(), SLICE);
			continue;
		}
		const int flushes = 1 + (random.rand(5) == 0 ? random.rand(3) : 0);
		for (int i = 0; i < flushes; i++) {
			const uint64_t begin = random.rand(4) == 0 ? (random.rand(SLICE / 2) & ~3u) : 0;
			const uint64_t end = random.rand(3) == 0 ? begin + ((random.rand(SLICE / 2) + 4) & ~3u) : SLICE;
			memcpy(data + begin, scene.ptr() + begin, end - begin);
			sent += buffer.flush(begin, end);
			written += end - begin;
			all_current = all_current && buffer.is_current(begin, end);
			if (i + 1 < flushes) {
				scene[random.rand(SLICE)] = random.rand(2);
			}
		}
	}
	CHECK(all_current);
	CHECK(sent * 2 < written);
}

} // namespace TestWebGPUSliceDiff
