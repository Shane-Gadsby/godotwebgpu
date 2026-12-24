/**************************************************************************/
/*  container_release.h                                                   */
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
#include "core/typedefs.h"

// Frees the shared data of Array and Dictionary without recursing without bound.
// Freeing a container frees the containers inside it, so a deeply nested one would
// overflow the stack. Past MAX_DEPTH nested releases, the data is put on a list,
// which the outermost release on the thread empties. The list is linked through
// the dead data itself (T::release_next), so it costs no memory.
struct ContainerRelease {
	enum Kind {
		KIND_ARRAY,
		KIND_DICTIONARY,
		KIND_MAX,
	};

	static constexpr uint32_t MAX_DEPTH = 64;

	static inline thread_local uint32_t depth = 0;
	static inline thread_local bool has_pending = false;
	// Frees the list of one kind of data. Set once that kind has been put on it.
	static inline thread_local void (*drains[KIND_MAX])() = {};

	template <typename T>
	struct Pending {
		static inline thread_local T *head = nullptr;

		static void drain() {
			while (head != nullptr) {
				T *data = head;
				head = data->release_next;
				memdelete(data);
			}
		}
	};

	// p_data's reference count must have reached zero.
	template <typename T>
	static _FORCE_INLINE_ void release(T *p_data) {
		if (unlikely(depth >= MAX_DEPTH)) {
			p_data->release_next = Pending<T>::head;
			Pending<T>::head = p_data;
			drains[T::RELEASE_KIND] = Pending<T>::drain;
			has_pending = true;
			return;
		}

		depth++;
		memdelete(p_data);
		if (depth == 1) {
			// Still at depth 1, so nested releases are bounded and end up on the lists.
			while (unlikely(has_pending)) {
				has_pending = false;
				for (void (*drain)() : drains) {
					if (drain != nullptr) {
						drain();
					}
				}
			}
		}
		depth--;
	}
};
