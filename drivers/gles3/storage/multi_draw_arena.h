/**************************************************************************/
/*  multi_draw_arena.h                                                    */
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

#ifdef GLES3_ENABLED

#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

#include <platform_gl.h>

namespace GLES3 {

// Shared vertex and index buffers holding a copy of the positions and indices of static mesh surfaces,
// so that depth-only draws of different meshes can be issued with one WEBGL_multi_draw call. WebGL 2 has
// no base vertex, so the indices are rewritten to point into the shared vertex buffer.
class MultiDrawArena {
public:
	enum Stream {
		STREAM_COMPRESSED, // 4 x unorm16 per position.
		STREAM_FLOAT, // 3 x float per position.
		STREAM_MAX,
	};

	static constexpr uint32_t MAX_SURFACE_VERTICES = 65536;
	static constexpr uint32_t MAX_SURFACE_INDICES = 1 << 18;

	struct Range {
		uint32_t offset = 0;
		uint32_t count = 0;
	};

	// Kept by each eligible mesh surface.
	struct Entry {
		Stream stream = STREAM_FLOAT;
		bool uploaded = false;
		bool failed = false;
		uint32_t vertex_count = 0;
		bool index_16 = true;
		// CPU indices of the full mesh and of each LOD, kept until the first upload.
		LocalVector<Vector<uint8_t>> cpu_indices;
		// Vertex range in the stream, then an index range for the full mesh and each LOD.
		Range vertices;
		LocalVector<Range> indices;
	};

private:
	// A growable GL buffer handed out in ranges. Units are elements, not bytes.
	struct Pool {
		GLuint buffer = 0;
		GLenum target = GL_ARRAY_BUFFER;
		uint32_t element_size = 4;
		uint32_t capacity = 0;
		uint32_t max_capacity = 0;
		LocalVector<Range> free_ranges; // Sorted by offset, never adjacent.

		bool allocate(uint32_t p_count, uint32_t &r_offset, bool &r_grew);
		void release(const Range &p_range);
		bool grow(uint32_t p_count);
	};

	Pool vertex_pools[STREAM_MAX];
	Pool index_pool;
	GLuint vertex_arrays[STREAM_MAX] = {};
	bool vertex_arrays_dirty = true;

public:
	bool upload(Entry &r_entry, GLuint p_vertex_buffer);
	void release(Entry &r_entry);
	// The vertex array with position in attribute 0 and the shared index buffer (32 bit indices).
	GLuint get_vertex_array(Stream p_stream);

	MultiDrawArena();
	~MultiDrawArena();
};

} // namespace GLES3

#endif // GLES3_ENABLED
