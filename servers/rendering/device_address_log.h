/**************************************************************************/
/*  device_address_log.h                                                  */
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

#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

// Which GPU buffer owns, or last owned, a device address: what a driver asks after a device lost error that reports the
// faulting address. Live buffers, and the last FREED_KEPT freed ones. Not thread safe: the caller locks.
class DeviceAddressLog {
public:
	static constexpr uint32_t FREED_KEPT = 8192;

	struct Range {
		uint64_t address = 0;
		uint64_t size = 0;
		uint32_t usage = 0;
		uint64_t serial = 0; // Order of creation.
		uint64_t freed_at = 0; // Order of freeing; 0 while live.
		String name;
	};

private:
	HashMap<uint64_t, Range> live; // By the driver's buffer id.
	LocalVector<Range> freed;
	uint32_t freed_next = 0;
	uint64_t serial = 0;

	static String _describe_range(const Range &p_range, uint64_t p_address) {
		String text = vformat("buffer #%d \"%s\" 0x%s, %d bytes, usage 0x%s, ", p_range.serial, p_range.name, String::num_uint64(p_range.address, 16), p_range.size, String::num_uint64(p_range.usage, 16));
		text += p_range.freed_at == 0 ? String("live") : vformat("freed (free #%d)", p_range.freed_at);
		if (p_address >= p_range.address + p_range.size) {
			text += vformat(", the address is %d bytes past its end", p_address - (p_range.address + p_range.size));
		} else {
			text += vformat(", at offset %d", p_address - p_range.address);
		}
		return text;
	}

public:
	void add(uint64_t p_id, uint64_t p_address, uint64_t p_size, uint32_t p_usage) {
		Range range;
		range.address = p_address;
		range.size = p_size;
		range.usage = p_usage;
		range.serial = ++serial;
		live[p_id] = range;
	}

	void set_name(uint64_t p_id, const String &p_name) {
		Range *range = live.getptr(p_id);
		if (range) {
			range->name = p_name;
		}
	}

	void remove(uint64_t p_id) {
		Range *range = live.getptr(p_id);
		if (!range) {
			return;
		}
		range->freed_at = ++serial;
		if (freed.size() < FREED_KEPT) {
			freed.push_back(*range);
		} else {
			freed[freed_next] = *range;
			freed_next = (freed_next + 1) % FREED_KEPT;
		}
		live.erase(p_id);
	}

	// Every buffer, live or freed, that holds p_address; with none, the one that ends nearest below it.
	String describe(uint64_t p_address) const {
		String text;
		const Range *nearest = nullptr;
		auto visit = [&](const Range &p_range) {
			if (p_address >= p_range.address && p_address - p_range.address < p_range.size) {
				text += "\n      in " + _describe_range(p_range, p_address);
			} else if (p_address >= p_range.address + p_range.size && (nearest == nullptr || p_range.address + p_range.size > nearest->address + nearest->size)) {
				nearest = &p_range;
			}
		};
		for (const KeyValue<uint64_t, Range> &E : live) {
			visit(E.value);
		}
		for (const Range &range : freed) {
			visit(range);
		}
		if (text.is_empty()) {
			text = nearest ? "\n      in no buffer; below it: " + _describe_range(*nearest, p_address) : String("\n      in no buffer, and none below it");
		}
		return text;
	}
};
