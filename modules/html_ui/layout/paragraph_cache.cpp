/**************************************************************************/
/*  paragraph_cache.cpp                                                   */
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

#include "paragraph_cache.h"

#include "core/templates/hash_map.h"
#include "servers/text/text_server.h"

namespace HtmlUI {

namespace {

struct Cache {
	HashMap<uint64_t, RID> available;
	HashMap<uint64_t, uint64_t> signature_of; // Every paragraph the cache knows, available or lent.
	static constexpr uint32_t MAX_AVAILABLE = 4096;
};

Cache &cache() {
	static Cache c;
	return c;
}

TextServer *text_server() {
	TextServerManager *m = TextServerManager::get_singleton();
	return m ? m->get_primary_interface().ptr() : nullptr;
}

} // namespace

RID paragraph_cache_acquire(uint64_t p_signature) {
	Cache &c = cache();
	HashMap<uint64_t, RID>::Iterator it = c.available.find(p_signature);
	if (!it) {
		return RID();
	}
	RID r = it->value;
	c.available.remove(it);
	return r;
}

void paragraph_cache_register(RID p_paragraph, uint64_t p_signature) {
	cache().signature_of[p_paragraph.get_id()] = p_signature;
}

void paragraph_cache_release(RID p_paragraph) {
	if (!p_paragraph.is_valid()) {
		return;
	}
	Cache &c = cache();
	TextServer *ts = text_server();
	HashMap<uint64_t, uint64_t>::Iterator known = c.signature_of.find(p_paragraph.get_id());
	if (!known) {
		if (ts) {
			ts->free_rid(p_paragraph);
		}
		return;
	}
	if (c.available.has(known->value)) {
		// Someone shaped the same text meanwhile.
		c.signature_of.remove(known);
		if (ts) {
			ts->free_rid(p_paragraph);
		}
		return;
	}
	if (c.available.size() >= Cache::MAX_AVAILABLE) {
		paragraph_cache_clear();
	}
	c.available[known->value] = p_paragraph;
}

void paragraph_cache_clear() {
	Cache &c = cache();
	TextServer *ts = text_server();
	for (const KeyValue<uint64_t, RID> &kv : c.available) {
		c.signature_of.erase(kv.value.get_id());
		if (ts) {
			ts->free_rid(kv.value);
		}
	}
	c.available.clear();
}

} // namespace HtmlUI
