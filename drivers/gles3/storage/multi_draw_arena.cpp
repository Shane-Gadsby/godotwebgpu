/**************************************************************************/
/*  multi_draw_arena.cpp                                                  */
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

#ifdef GLES3_ENABLED

#include "multi_draw_arena.h"

#include "drivers/gles3/storage/utilities.h"

using namespace GLES3;

// 64 MiB a buffer. A surface that does not fit is drawn on its own, as before.
static constexpr uint32_t MAX_POOL_BYTES = 64 << 20;
static constexpr uint32_t FIRST_POOL_BYTES = 1 << 20;

bool MultiDrawArena::Pool::grow(uint32_t p_count) {
	uint32_t new_capacity = MAX(capacity * 2, FIRST_POOL_BYTES / element_size);
	while (new_capacity - capacity < p_count) {
		new_capacity *= 2;
	}
	new_capacity = MIN(new_capacity, max_capacity);
	if (new_capacity <= capacity) {
		return false;
	}

	GLuint new_buffer = 0;
	glGenBuffers(1, &new_buffer);
	// An element array buffer must be bound to that target first: WebGL 2 keeps index and other data apart.
	glBindVertexArray(0);
	glBindBuffer(target, new_buffer);
	Utilities::get_singleton()->buffer_allocate_data(target, new_buffer, new_capacity * element_size, nullptr, GL_STATIC_DRAW, "Multi-draw arena");
	glBindBuffer(target, 0);
	if (buffer != 0) {
		glBindBuffer(GL_COPY_READ_BUFFER, buffer);
		glBindBuffer(GL_COPY_WRITE_BUFFER, new_buffer);
		glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, capacity * element_size);
		glBindBuffer(GL_COPY_READ_BUFFER, 0);
		glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
		Utilities::get_singleton()->buffer_free_data(buffer);
	}
	buffer = new_buffer;

	Range added;
	added.offset = capacity;
	added.count = new_capacity - capacity;
	capacity = new_capacity;
	release(added);
	return true;
}

bool MultiDrawArena::Pool::allocate(uint32_t p_count, uint32_t &r_offset, bool &r_grew) {
	for (int attempt = 0; attempt < 2; attempt++) {
		for (uint32_t i = 0; i < free_ranges.size(); i++) {
			if (free_ranges[i].count < p_count) {
				continue;
			}
			r_offset = free_ranges[i].offset;
			free_ranges[i].offset += p_count;
			free_ranges[i].count -= p_count;
			if (free_ranges[i].count == 0) {
				free_ranges.remove_at(i);
			}
			return true;
		}
		if (attempt == 0) {
			if (!grow(p_count)) {
				return false;
			}
			r_grew = true;
		}
	}
	return false;
}

void MultiDrawArena::Pool::release(const Range &p_range) {
	if (p_range.count == 0) {
		return;
	}
	uint32_t at = 0;
	while (at < free_ranges.size() && free_ranges[at].offset < p_range.offset) {
		at++;
	}
	free_ranges.insert(at, p_range);
	// Join with the following range, then with the preceding one.
	if (at + 1 < free_ranges.size() && free_ranges[at].offset + free_ranges[at].count == free_ranges[at + 1].offset) {
		free_ranges[at].count += free_ranges[at + 1].count;
		free_ranges.remove_at(at + 1);
	}
	if (at > 0 && free_ranges[at - 1].offset + free_ranges[at - 1].count == free_ranges[at].offset) {
		free_ranges[at - 1].count += free_ranges[at].count;
		free_ranges.remove_at(at);
	}
}

bool MultiDrawArena::upload(Entry &r_entry, GLuint p_vertex_buffer) {
	if (r_entry.uploaded) {
		return true;
	}
	if (r_entry.failed) {
		return false;
	}

	Pool &vertex_pool = vertex_pools[r_entry.stream];
	bool grew = false;
	uint32_t offset = 0;
	if (!vertex_pool.allocate(r_entry.vertex_count, offset, grew)) {
		r_entry.failed = true;
		r_entry.cpu_indices.reset();
		return false;
	}
	// A pool that grew has a new buffer, so the vertex arrays are rebuilt even if this upload fails.
	vertex_arrays_dirty = vertex_arrays_dirty || grew;
	r_entry.vertices.offset = offset;
	r_entry.vertices.count = r_entry.vertex_count;

	LocalVector<uint32_t> rebased;
	const uint32_t index_size = r_entry.index_16 ? 2 : 4;
	for (const Vector<uint8_t> &source : r_entry.cpu_indices) {
		Range range;
		range.count = source.size() / index_size;
		const bool allocated = index_pool.allocate(range.count, range.offset, grew);
		vertex_arrays_dirty = vertex_arrays_dirty || grew;
		if (!allocated) {
			release(r_entry);
			r_entry.failed = true;
			r_entry.cpu_indices.reset();
			return false;
		}
		r_entry.indices.push_back(range);

		rebased.resize(range.count);
		const uint8_t *read = source.ptr();
		for (uint32_t i = 0; i < range.count; i++) {
			uint32_t index = r_entry.index_16 ? reinterpret_cast<const uint16_t *>(read)[i] : reinterpret_cast<const uint32_t *>(read)[i];
			rebased[i] = r_entry.vertices.offset + MIN(index, r_entry.vertex_count - 1);
		}
		glBindVertexArray(0);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, index_pool.buffer);
		glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, range.offset * sizeof(uint32_t), range.count * sizeof(uint32_t), rebased.ptr());
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	}

	// The positions lead the surface's vertex buffer, so they copy across on the GPU. Done after the allocations,
	// which may have replaced the pool's buffer.
	glBindBuffer(GL_COPY_READ_BUFFER, p_vertex_buffer);
	glBindBuffer(GL_COPY_WRITE_BUFFER, vertex_pool.buffer);
	glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, r_entry.vertices.offset * vertex_pool.element_size, r_entry.vertex_count * vertex_pool.element_size);
	glBindBuffer(GL_COPY_READ_BUFFER, 0);
	glBindBuffer(GL_COPY_WRITE_BUFFER, 0);

	r_entry.cpu_indices.reset();
	r_entry.uploaded = true;
	return true;
}

void MultiDrawArena::release(Entry &r_entry) {
	vertex_pools[r_entry.stream].release(r_entry.vertices);
	for (const Range &range : r_entry.indices) {
		index_pool.release(range);
	}
	r_entry.vertices = Range();
	r_entry.indices.clear();
	r_entry.uploaded = false;
}

GLuint MultiDrawArena::get_vertex_array(Stream p_stream) {
	if (vertex_arrays_dirty) {
		for (int i = 0; i < STREAM_MAX; i++) {
			if (vertex_pools[i].buffer == 0) {
				continue;
			}
			if (vertex_arrays[i] == 0) {
				glGenVertexArrays(1, &vertex_arrays[i]);
			}
			glBindVertexArray(vertex_arrays[i]);
			glBindBuffer(GL_ARRAY_BUFFER, vertex_pools[i].buffer);
			if (i == STREAM_COMPRESSED) {
				glVertexAttribPointer(0, 4, GL_UNSIGNED_SHORT, GL_TRUE, vertex_pools[i].element_size, nullptr);
			} else {
				glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, vertex_pools[i].element_size, nullptr);
			}
			glEnableVertexAttribArray(0);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, index_pool.buffer);
		}
		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		vertex_arrays_dirty = false;
	}
	return vertex_arrays[p_stream];
}

MultiDrawArena::MultiDrawArena() {
	vertex_pools[STREAM_COMPRESSED].element_size = 4 * sizeof(uint16_t);
	vertex_pools[STREAM_FLOAT].element_size = 3 * sizeof(float);
	for (Pool &pool : vertex_pools) {
		pool.max_capacity = MAX_POOL_BYTES / pool.element_size;
	}
	index_pool.target = GL_ELEMENT_ARRAY_BUFFER;
	index_pool.element_size = sizeof(uint32_t);
	index_pool.max_capacity = MAX_POOL_BYTES / index_pool.element_size;
}

MultiDrawArena::~MultiDrawArena() {
	for (int i = 0; i < STREAM_MAX; i++) {
		if (vertex_arrays[i] != 0) {
			glDeleteVertexArrays(1, &vertex_arrays[i]);
		}
		if (vertex_pools[i].buffer != 0) {
			Utilities::get_singleton()->buffer_free_data(vertex_pools[i].buffer);
		}
	}
	if (index_pool.buffer != 0) {
		Utilities::get_singleton()->buffer_free_data(index_pool.buffer);
	}
}

#endif // GLES3_ENABLED
