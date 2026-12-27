/**************************************************************************/
/*  skinned_normals.cpp                                                   */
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

#include "skinned_normals.h"

#include "core/math/vector2.h"
#include "core/math/vector3.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

// As in skeleton_encoding_inc.glsl.
static uint32_t _encode_normal(const Vector3 &p_normal) {
	const Vector2 oct = p_normal.octahedron_encode();
	const uint32_t x = (uint32_t)CLAMP(oct.x * 65535.0f, 0.0f, 65535.0f);
	const uint32_t y = (uint32_t)CLAMP(oct.y * 65535.0f, 0.0f, 65535.0f);
	return x | (y << 16);
}

SkinnedNormals::Data SkinnedNormals::build(const Vector<uint8_t> &p_vertex_data, const Vector<uint8_t> &p_index_data, uint32_t p_vertex_count) {
	Data data;
	ERR_FAIL_COND_V(p_vertex_count == 0 || (uint64_t)p_vertex_data.size() < (uint64_t)p_vertex_count * 12, data);

	const float *floats = reinterpret_cast<const float *>(p_vertex_data.ptr());
	LocalVector<Vector3> positions;
	positions.resize(p_vertex_count);
	LocalVector<uint32_t> welded;
	welded.resize(p_vertex_count);
	HashMap<Vector3, uint32_t> first_at;
	for (uint32_t i = 0; i < p_vertex_count; i++) {
		positions[i] = Vector3(floats[i * 3], floats[i * 3 + 1], floats[i * 3 + 2]);
		const HashMap<Vector3, uint32_t>::ConstIterator E = first_at.find(positions[i]);
		welded[i] = E ? E->value : i;
		if (!E) {
			first_at.insert(positions[i], i);
		}
	}

	const bool index_16 = p_vertex_count <= 65536;
	const uint32_t index_count = p_index_data.is_empty() ? p_vertex_count : p_index_data.size() / (index_16 ? 2 : 4);
	LocalVector<uint32_t> indices;
	indices.resize(index_count - index_count % 3);
	for (uint32_t i = 0; i < indices.size(); i++) {
		if (p_index_data.is_empty()) {
			indices[i] = i;
		} else if (index_16) {
			indices[i] = reinterpret_cast<const uint16_t *>(p_index_data.ptr())[i];
		} else {
			indices[i] = reinterpret_cast<const uint32_t *>(p_index_data.ptr())[i];
		}
		ERR_FAIL_UNSIGNED_INDEX_V(indices[i], p_vertex_count, data);
	}

	// The triangles around each welded position, and the rest surface normal they give it.
	LocalVector<uint32_t> counts;
	counts.resize_initialized(p_vertex_count);
	LocalVector<Vector3> sums;
	sums.resize(p_vertex_count);
	for (Vector3 &sum : sums) {
		sum = Vector3();
	}
	for (uint32_t i = 0; i < indices.size(); i += 3) {
		const Vector3 a = positions[indices[i]];
		const Vector3 normal = (positions[indices[i + 2]] - a).cross(positions[indices[i + 1]] - a);
		for (uint32_t k = 0; k < 3; k++) {
			counts[welded[indices[i + k]]]++;
			sums[welded[indices[i + k]]] += normal;
		}
	}

	data.packed_neighbors = p_vertex_count <= 65536;
	const uint32_t entry_words = data.packed_neighbors ? 1 : 2;
	LocalVector<uint32_t> first;
	first.resize(p_vertex_count);
	uint32_t size = p_vertex_count * 3;
	for (uint32_t i = 0; i < p_vertex_count; i++) {
		first[i] = size;
		size += counts[i] * entry_words; // Zero for all but the first vertex at a position.
	}

	data.words.resize(size);
	uint32_t *words = data.words.ptrw();
	LocalVector<uint32_t> filled;
	filled.resize_initialized(p_vertex_count);
	for (uint32_t i = 0; i < indices.size(); i += 3) {
		for (uint32_t k = 0; k < 3; k++) {
			const uint32_t at = welded[indices[i + k]];
			const uint32_t next = indices[i + (k + 1) % 3];
			const uint32_t previous = indices[i + (k + 2) % 3];
			const uint32_t offset = first[at] + filled[at]++ * entry_words;
			if (data.packed_neighbors) {
				words[offset] = next | (previous << 16);
			} else {
				words[offset] = next;
				words[offset + 1] = previous;
			}
		}
	}

	for (uint32_t i = 0; i < p_vertex_count; i++) {
		const uint32_t at = welded[i];
		// Not normalized(): it gives up on the tiny cross products of millimeter triangles.
		const real_t length = sums[at].length();
		words[i * 3] = first[at];
		words[i * 3 + 1] = length > 0 ? counts[at] : 0;
		words[i * 3 + 2] = _encode_normal(length > 0 ? sums[at] / length : Vector3(0, 0, 1));
	}
	return data;
}
