/**************************************************************************/
/*  object_release.h                                                      */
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
#include "core/templates/local_vector.h"
#include "core/typedefs.h"

// Frees the RefCounted objects and custom callables a Variant or Callable held the
// last reference to, without recursing without bound. Freeing one frees what it
// holds, so a long chain (a linked list, lambdas capturing each other) would
// overflow the stack. Past MAX_DEPTH nested releases, the object is put on a list,
// which the outermost release on the thread empties. Like ContainerRelease, but the
// list is allocated: a dead object is still reachable through its ObjectID, so no
// field of it can be borrowed to link the list.
class ObjectRelease {
	static constexpr uint32_t MAX_DEPTH = 64;

	struct Dead {
		void *data;
		void (*free)(void *);
	};

	static inline thread_local uint32_t depth = 0;
	static inline thread_local LocalVector<Dead> *dead = nullptr;

	template <typename T>
	static void _free(void *p_data) {
		memdelete(static_cast<T *>(p_data));
	}

	static _NO_INLINE_ void _defer(void *p_data, void (*p_free)(void *)) {
		if (dead == nullptr) {
			dead = memnew(LocalVector<Dead>);
		}
		dead->push_back({ p_data, p_free });
	}

	static _NO_INLINE_ void _drain() {
		// Still at depth 1, so nested releases are bounded and end up on the list.
		while (!dead->is_empty()) {
			const Dead next = (*dead)[dead->size() - 1];
			dead->resize(dead->size() - 1);
			next.free(next.data);
		}
		memdelete(dead);
		dead = nullptr;
	}

public:
	// p_data's reference count must have reached zero.
	// Kept out of line on purpose: freeing costs far more than a call, while inlined here it made
	// `Variant::ObjData::unref()` too big to inline into its callers (see `ObjData::ref()`).
	template <typename T>
	static _NO_INLINE_ void release(T *p_data) {
		// Read the thread-local once: freeing p_data leaves it as it found it.
		const uint32_t d = depth;
		if (unlikely(d >= MAX_DEPTH)) {
			_defer(p_data, _free<T>);
			return;
		}

		depth = d + 1;
		memdelete(p_data);
		if (d == 0 && unlikely(dead != nullptr)) {
			_drain();
		}
		depth = d;
	}
};
