/**************************************************************************/
/*  skinned_normals.h                                                     */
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

#include "core/templates/vector.h"

// What skeleton_normals.glsl needs to know about a surface's triangles.
namespace SkinnedNormals {

struct Data {
	// Per vertex: first triangle entry, entry count, rest surface normal (octahedral). Then the entries: the other two
	// corners of a triangle around a vertex, in winding order, as two words or (packed_neighbors) one. Vertices at the
	// same position share their entries, so seams stay continuous. Empty if the surface is unusable.
	Vector<uint32_t> words;
	bool packed_neighbors = false;
};

// p_vertex_data begins with the positions, three floats each. p_index_data is 16 bit for up to 65536 vertices, else 32
// bit, and empty for an unindexed surface.
Data build(const Vector<uint8_t> &p_vertex_data, const Vector<uint8_t> &p_index_data, uint32_t p_vertex_count);

} // namespace SkinnedNormals
