/**************************************************************************/
/*  file_access_miss_cache.cpp                                            */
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

#include "file_access_miss_cache.h"

SafeFlag FileAccessMissCache::enabled;

namespace {
Mutex miss_cache_mutex;
HashSet<String> miss_cache_paths;
uint64_t miss_cache_generation = 0;
int32_t miss_cache_seen_external_changes = 0;
} // namespace

void FileAccessMissCache::set_enabled(bool p_enabled) {
	if (p_enabled) {
		enabled.set();
	} else {
		enabled.clear();
		invalidate();
	}
}

bool FileAccessMissCache::has_miss(const String &p_path, uint64_t &r_generation) {
	MutexLock lock(miss_cache_mutex);
	const int32_t external = external_changes;
	if (external != miss_cache_seen_external_changes) {
		miss_cache_seen_external_changes = external;
		miss_cache_generation++;
		miss_cache_paths.clear();
	}
	r_generation = miss_cache_generation;
	return miss_cache_paths.has(p_path);
}

void FileAccessMissCache::add_miss(const String &p_path, uint64_t p_generation) {
	MutexLock lock(miss_cache_mutex);
	if (p_generation == miss_cache_generation) {
		miss_cache_paths.insert(p_path);
	}
}

void FileAccessMissCache::invalidate() {
	MutexLock lock(miss_cache_mutex);
	miss_cache_generation++;
	miss_cache_paths.clear();
}

int FileAccessMissCache::get_miss_count() {
	MutexLock lock(miss_cache_mutex);
	return miss_cache_paths.size();
}

uint64_t FileAccessMissCache::get_generation() {
	MutexLock lock(miss_cache_mutex);
	return miss_cache_generation;
}
