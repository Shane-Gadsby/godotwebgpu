/**************************************************************************/
/*  test_skinned_normals.cpp                                              */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_skinned_normals)

#include "core/math/vector2.h"
#include "core/math/vector3.h"
#include "servers/rendering/renderer_rd/storage_rd/skinned_normals.h"

namespace TestSkinnedNormals {

static Vector<uint8_t> bytes(const Vector<Vector3> &p_positions) {
	Vector<uint8_t> out;
	out.resize(p_positions.size() * 12);
	float *w = reinterpret_cast<float *>(out.ptrw());
	for (const Vector3 &p : p_positions) {
		*w++ = p.x;
		*w++ = p.y;
		*w++ = p.z;
	}
	return out;
}

static Vector<uint8_t> indices_16(const Vector<uint16_t> &p_indices) {
	Vector<uint8_t> out;
	out.resize(p_indices.size() * 2);
	memcpy(out.ptrw(), p_indices.ptr(), out.size());
	return out;
}

static Vector3 decode(uint32_t p_word) {
	return Vector3::octahedron_decode(Vector2((p_word & 0xFFFF) / 65535.0, (p_word >> 16) / 65535.0));
}

TEST_CASE("[SkinnedNormals] Vertices split at a seam share their triangles and rest normal") {
	// Two triangles folded along an edge of millimetres, its two ends split as along a UV seam.
	const Vector<Vector3> positions = { Vector3(0, 0, 0), Vector3(0.001, 0, 0), Vector3(0, 0.001, 0),
		Vector3(0, 0, 0), Vector3(0, 0.001, 0), Vector3(0, 0, 0.001) };
	const SkinnedNormals::Data data = SkinnedNormals::build(bytes(positions), indices_16({ 0, 2, 1, 3, 5, 4 }), positions.size());
	REQUIRE(data.packed_neighbors);
	REQUIRE(data.words.size() == 6 * 3 + 6);

	for (const int pair : { 0, 2 }) {
		const int twin = pair == 0 ? 3 : 4;
		CHECK(data.words[pair * 3] == data.words[twin * 3]);
		CHECK_MESSAGE(data.words[pair * 3 + 1] == 2, "Both triangles, though each uses one of the two split vertices.");
		CHECK(data.words[twin * 3 + 1] == 2);
		CHECK(data.words[pair * 3 + 2] == data.words[twin * 3 + 2]);
		CHECK(decode(data.words[pair * 3 + 2]).dot(Vector3(1, 0, 1).normalized()) > 0.9999);
	}
	CHECK(data.words[1 * 3 + 1] == 1);
	CHECK(decode(data.words[1 * 3 + 2]).dot(Vector3(0, 0, 1)) > 0.999);
}

TEST_CASE("[SkinnedNormals] Entries hold the other corners in winding order") {
	const Vector<Vector3> positions = { Vector3(0, 0, 0), Vector3(1, 0, 0), Vector3(0, 1, 0) };
	const SkinnedNormals::Data data = SkinnedNormals::build(bytes(positions), Vector<uint8_t>(), 3);
	REQUIRE(data.words.size() == 12);
	for (uint32_t i = 0; i < 3; i++) {
		const uint32_t entry = data.words[data.words[i * 3]];
		CHECK((entry & 0xFFFF) == (i + 1) % 3);
		CHECK((entry >> 16) == (i + 2) % 3);
	}
}

TEST_CASE("[SkinnedNormals] Above 65536 vertices the corners take a word each") {
	Vector<Vector3> positions;
	positions.resize(70000);
	for (int i = 0; i < positions.size(); i++) {
		positions.write[i] = Vector3(i, 0, 0);
	}
	positions.write[69999] = Vector3(0, 1, 0);
	Vector<uint8_t> indices;
	indices.resize(12);
	const uint32_t corners[3] = { 0, 69998, 69999 };
	memcpy(indices.ptrw(), corners, 12);
	const SkinnedNormals::Data data = SkinnedNormals::build(bytes(positions), indices, positions.size());
	CHECK_FALSE(data.packed_neighbors);
	REQUIRE(data.words.size() == 70000 * 3 + 6);
	const uint32_t first = data.words[0];
	CHECK(data.words[first] == 69998);
	CHECK(data.words[first + 1] == 69999);
}

} // namespace TestSkinnedNormals
