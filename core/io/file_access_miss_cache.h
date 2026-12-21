/**************************************************************************/
/*  file_access_miss_cache.h                                              */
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

#include "core/os/mutex.h"
#include "core/string/ustring.h"
#include "core/templates/hash_set.h"
#include "core/templates/safe_refcount.h"

// A negative cache for `res://` lookups that fall through the packs to the file system.
//
// A web export with a pack mounted keeps `res://` readable from Emscripten's in-memory file system as well, so a game that
// writes a file under `res://` at run time can read it back. The price is that every lookup the pack cannot answer (a
// type probe for `x.tres` when only `x.tres.remap` is packed, the `.import` file of a file that was never imported,
// the same script path asked again by each analyzed script) is a path walk through JavaScript, several times a path.
//
// While enabled, a `res://` path the file system said does not exist stays a miss until the file system is changed through
// the engine: every write-mode open and close, rename, remove, link and directory creation clears the whole cache. Pack
// contents are never cached here: the pack is asked first, so a file that a later pack holds is found as before.
//
// What it cannot see is a change made outside the engine (JavaScript writing to the file system's own API). The web
// shell's `copyToFS()` reports its writes.
class FileAccessMissCache {
	static SafeFlag enabled;
	// Bumped by code that changes the file system outside the engine's own file classes (the web shell's copyToFS()).
	static inline volatile int32_t external_changes = 0;

public:
	// Off by default and on only where a pack is mounted on the web: elsewhere the file system is the project.
	static void set_enabled(bool p_enabled);
	static _ALWAYS_INLINE_ bool is_enabled() { return enabled.is_set(); }

	// True when `p_path` is a known miss. `r_generation` is the state to hand to add_miss().
	static bool has_miss(const String &p_path, uint64_t &r_generation);
	// Records a miss found by a lookup that began at `p_generation`: dropped when the file system changed since.
	static void add_miss(const String &p_path, uint64_t p_generation);
	// Forgets every miss. Call after a change to the file system, not before: a lookup racing the change is then
	// either started after it or dropped.
	static void invalidate();

	// Where the host writes its change count; has_miss() clears the cache when it moves.
	static volatile int32_t *get_external_change_counter() { return &external_changes; }

	static int get_miss_count();
	static uint64_t get_generation();

	// Clears the cache when the scope ends, if it is enabled then and `active`: the way for a function that changes the file
	// system (and has several returns) to say so after the change.
	struct InvalidateOnExit {
		bool active = true;
		~InvalidateOnExit() {
			if (active && is_enabled()) {
				invalidate();
			}
		}
	};

	// Only paths in a resource directory are cached.
	static _ALWAYS_INLINE_ bool is_cacheable_path(const String &p_path) { return p_path.begins_with("res://"); }
};
