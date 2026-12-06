/**************************************************************************/
/*  virtual_geometry_data.h                                               */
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

#include "core/math/aabb.h"
#include "core/templates/vector.h"
#include "core/typedefs.h"

#include <string.h>

// Virtualized geometry: the cluster DAG of one mesh surface.
//
// The surface's triangles are cut into clusters of at most CLUSTER_MAX_TRIANGLES. Clusters are grouped, merged,
// simplified and cut again, level by level, until one is left. Every cluster index refers to the surface's own
// vertex buffer (simplification only ever keeps existing vertices), so the data here is only clusters and indices.
//
// A cluster is drawn when its own error, projected to pixels, is within the threshold and its parent's is not. All
// clusters of a group share the same parent (and the same self) bounds and error, so they decide the same way and the
// drawn set is always a consistent cut of the DAG.
//
// Serialized as one byte array: Header, then `cluster_count` Clusters, then `index_count` uint32 indices.
namespace VirtualGeometry {

constexpr uint32_t MAGIC = 0x4f454756; // "VGEO"
constexpr uint32_t VERSION = 1;
constexpr uint32_t CLUSTER_MAX_TRIANGLES = 128;
constexpr uint32_t CLUSTER_MAX_VERTICES = 64;

struct Header {
	uint32_t magic = MAGIC;
	uint32_t version = VERSION;
	uint32_t cluster_count = 0;
	uint32_t index_count = 0;
	uint32_t leaf_cluster_count = 0; // Clusters at level 0: an upper bound on how many a cut can hold.
	uint32_t level_count = 0;
	uint32_t source_triangle_count = 0;
	uint32_t source_vertex_count = 0; // The vertex count the indices were built for; a mismatch means the surface changed.
};

// 64 bytes, std430-compatible (three vec4, then four 4-byte values).
struct Cluster {
	float bounds_center[3];
	float bounds_radius;
	float lod_center[3]; // The group that made this cluster.
	float lod_radius;
	float parent_center[3]; // The group that consumes it.
	float parent_radius;
	float self_error; // Object space distance; 0 at level 0.
	float parent_error; // FLT_MAX for a cluster nothing replaces.
	uint32_t first_index;
	uint32_t triangle_count_and_level; // Triangle count in the low 16 bits, level in the high 16.

	_FORCE_INLINE_ uint32_t get_triangle_count() const { return triangle_count_and_level & 0xffff; }
	_FORCE_INLINE_ uint32_t get_level() const { return triangle_count_and_level >> 16; }
};
static_assert(sizeof(Cluster) == 64, "Cluster must match the shader's struct.");

struct View {
	Header header;
	const Cluster *clusters = nullptr;
	const uint32_t *indices = nullptr;

	_FORCE_INLINE_ bool is_valid() const { return clusters != nullptr && header.cluster_count > 0; }
};

// Reads a serialized blob without copying. The pointers stay valid as long as the bytes do.
inline bool parse(const Vector<uint8_t> &p_data, View &r_view) {
	if ((size_t)p_data.size() < sizeof(Header)) {
		return false;
	}
	const uint8_t *ptr = p_data.ptr();
	memcpy(&r_view.header, ptr, sizeof(Header));
	const Header &h = r_view.header;
	if (h.magic != MAGIC || h.version != VERSION) {
		return false;
	}
	const uint64_t expected = sizeof(Header) + (uint64_t)h.cluster_count * sizeof(Cluster) + (uint64_t)h.index_count * sizeof(uint32_t);
	if (expected != (uint64_t)p_data.size()) {
		return false;
	}
	// The header is 32 bytes and the clusters 64, so everything after it stays 4-byte aligned.
	r_view.clusters = reinterpret_cast<const Cluster *>(ptr + sizeof(Header));
	r_view.indices = reinterpret_cast<const uint32_t *>(ptr + sizeof(Header) + (size_t)h.cluster_count * sizeof(Cluster));
	return true;
}

inline Vector<uint8_t> serialize(const Header &p_header, const Vector<Cluster> &p_clusters, const Vector<uint32_t> &p_indices) {
	Vector<uint8_t> out;
	out.resize(sizeof(Header) + (size_t)p_clusters.size() * sizeof(Cluster) + (size_t)p_indices.size() * sizeof(uint32_t));
	uint8_t *w = out.ptrw();
	memcpy(w, &p_header, sizeof(Header));
	w += sizeof(Header);
	if (p_clusters.size()) {
		memcpy(w, p_clusters.ptr(), (size_t)p_clusters.size() * sizeof(Cluster));
	}
	w += (size_t)p_clusters.size() * sizeof(Cluster);
	if (p_indices.size()) {
		memcpy(w, p_indices.ptr(), (size_t)p_indices.size() * sizeof(uint32_t));
	}
	return out;
}

} // namespace VirtualGeometry
