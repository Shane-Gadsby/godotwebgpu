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
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"
#include "core/typedefs.h"

#include <string.h>

// Virtualized geometry: the cluster DAG of one mesh surface.
//
// The surface's triangles are cut into clusters of at most CLUSTER_MAX_TRIANGLES. Clusters are grouped, merged,
// simplified and cut again, level by level, until one is left. Every cluster index refers to the surface's own
// vertex buffer (simplification only ever keeps existing vertices), so the data here is only clusters and their
// triangles.
//
// A cluster is drawn when its own error, projected to pixels, is within the threshold and its parent's is not. All
// clusters of a group share the same parent (and the same self) bounds and error, so they decide the same way and the
// drawn set is always a consistent cut of the DAG.
//
// The clusters of each level are also gathered into "tasks" of at most TASK_MAX_CLUSTERS neighbouring clusters each
// (split along the longest axis at the median, so a task is spatially tight; the clusters are stored in task order). A
// task carries a bounding sphere and the smallest self error and the largest parent error of its clusters. The GPU
// cull first tests each task of each instance as a whole and only then the clusters of the tasks that pass, so its cost
// follows the tasks (a 64th of the clusters) plus what is in view, not every cluster of every instance.
//
// A cluster's triangles are stored compactly, in the "payload", which is cut into pages of at most PAGE_WORDS words so it
// can be streamed. A page starts with its vertex list (the global indices of the vertices its clusters use, at most
// PAGE_VERTICES, 32 bits each); each of its clusters then has a table of its own vertices as 16-bit positions in that list
// (padded to a whole word) and its triangles as three 8-bit positions in the table each (padded to a whole word). Because a
// page names its vertices, their data can be copied out of the surface into a slot of a vertex pool beside the page, so
// the GPU holds only the vertices of the pages that are resident: the cull then writes `slot * PAGE_VERTICES + position`
// as the index. Without the vertex pool the cull reads the global index from the page's list instead and the draw uses the
// surface's own vertex buffer. Either way the cull writes the 32-bit indices of the clusters it draws into a transient
// index buffer each frame.
//
// A page holds whole "sibling sets", the clusters one group consumed (the ones that share a parent sphere and error),
// because the group's decision to refine needs all its children or none. A cluster says which page its payload is in and
// where in the page, and which page holds the children of the group that made it (so a cut can use the coarser cluster
// while that page is missing). Pages are ordered coarsest first, and a page lists the pages it depends on, those that hold
// the clusters its sets' groups made (always earlier in the order): a page may be resident only when everything it
// depends on is, so a missing page always has a resident stand-in. The coarsest pages are marked pinned.
//
// Serialized as one byte array: Header, then `cluster_count` Clusters, `task_count` Tasks, `page_count` PageInfos,
// `dep_count` uint32 page indices and `payload_words` uint32 words of payload (the pages one after the other).
//
// Versions: 1 had 32-bit indices for every cluster and no tasks, 2 added the tasks, 3 the compact payload, 4 the pages, 5
// a vertex list per page (and 16-bit tables into it). Versions 1 and 4 left the development branch; upgrade() reads them.
namespace VirtualGeometry {

constexpr uint32_t MAGIC = 0x4f454756; // "VGEO"
constexpr uint32_t VERSION = 5;
constexpr uint32_t CLUSTER_MAX_TRIANGLES = 128;
constexpr uint32_t CLUSTER_MAX_VERTICES = 64;
constexpr uint32_t TASK_MAX_CLUSTERS = 64; // The width of a workgroup of the cull.
constexpr uint32_t NO_PAGE = 0xffffffffu;
constexpr uint32_t PAGE_WORDS = 8192; // 32 KB: the size of a slot of the GPU's page pool.
constexpr uint32_t PAGE_VERTICES = 2048; // The most vertices a page uses: a slot of the vertex pool, in vertices.
constexpr uint32_t PAGE_FLAG_PINNED = 1;

struct Header {
	uint32_t magic = MAGIC;
	uint32_t version = VERSION;
	uint32_t cluster_count = 0;
	uint32_t payload_words = 0;
	uint32_t leaf_cluster_count = 0; // Clusters at level 0: an upper bound on how many a cut can hold.
	uint32_t level_count = 0;
	uint32_t source_triangle_count = 0;
	uint32_t source_vertex_count = 0; // The vertex count the indices were built for; a mismatch means the surface changed.
	uint32_t task_count = 0;
	uint32_t page_count = 0;
	uint32_t dep_count = 0;
	uint32_t page_vertex_count = 0; // The vertex lists of every page together (a vertex two pages use counts twice).
};
static_assert(sizeof(Header) == 48, "Header layout.");

// 80 bytes, std430-compatible (five vec4 worth: three spheres, then eight 4-byte values).
struct Cluster {
	float bounds_center[3];
	float bounds_radius;
	float lod_center[3]; // The group that made this cluster.
	float lod_radius;
	float parent_center[3]; // The group that consumes it.
	float parent_radius;
	float self_error; // Object space distance; 0 at level 0.
	float parent_error; // FLT_MAX for a cluster nothing replaces.
	uint32_t data_offset; // Where its vertex table (16-bit positions in the page's vertex list) starts, in words from the start of its page.
	uint32_t info; // Triangle count in the low 8 bits, vertex count in the next 8, level in the high 16.
	uint32_t page; // The page its payload is in.
	uint32_t child_page; // The page of the clusters the group that made this one consumed (NO_PAGE at level 0).
	uint32_t reserved[2];

	_FORCE_INLINE_ uint32_t get_triangle_count() const { return info & 0xff; }
	_FORCE_INLINE_ uint32_t get_vertex_count() const { return (info >> 8) & 0xff; }
	_FORCE_INLINE_ uint32_t get_level() const { return info >> 16; }
	static _FORCE_INLINE_ uint32_t make_info(uint32_t p_triangles, uint32_t p_vertices, uint32_t p_level) { return p_triangles | (p_vertices << 8) | (p_level << 16); }
};
static_assert(sizeof(Cluster) == 80, "Cluster must match the shader's struct.");

// 32 bytes. The clusters of a task are consecutive clusters starting at `first`.
struct Task {
	float center[3]; // A sphere around every sphere (bounds, own and parent LOD) of the clusters in the task.
	float radius;
	float min_self_error; // The least self error of any cluster in it.
	float max_parent_error; // The most parent error of any cluster in it (FLT_MAX when one has no parent).
	uint32_t first;
	uint32_t count;
};
static_assert(sizeof(Task) == 32, "Task must match the shader's struct.");

// 40 bytes. A page is `size_words` words of the payload from `offset_words`; the first `vertex_count` are its vertex list.
struct PageInfo {
	uint32_t offset_words;
	uint32_t size_words;
	uint32_t dep_first; // Its dependencies are deps[dep_first, dep_first + dep_count).
	uint32_t dep_count;
	uint32_t min_level; // The lowest and highest level of the clusters in it.
	uint32_t max_level;
	uint32_t flags;
	uint32_t cluster_count;
	uint32_t vertex_count;
	uint32_t reserved;

	_FORCE_INLINE_ bool is_pinned() const { return flags & PAGE_FLAG_PINNED; }
};
static_assert(sizeof(PageInfo) == 40, "PageInfo layout.");

struct View {
	Header header;
	const Cluster *clusters = nullptr;
	const Task *tasks = nullptr;
	const PageInfo *pages = nullptr;
	const uint32_t *deps = nullptr;
	const uint32_t *payload = nullptr;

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
	const uint64_t expected = sizeof(Header) + (uint64_t)h.cluster_count * sizeof(Cluster) + (uint64_t)h.task_count * sizeof(Task) + (uint64_t)h.page_count * sizeof(PageInfo) + (uint64_t)h.dep_count * sizeof(uint32_t) + (uint64_t)h.payload_words * sizeof(uint32_t);
	if (expected != (uint64_t)p_data.size()) {
		return false;
	}
	// Every section is a multiple of four bytes, so everything after the header stays 4-byte aligned.
	const uint8_t *at = ptr + sizeof(Header);
	r_view.clusters = reinterpret_cast<const Cluster *>(at);
	at += (size_t)h.cluster_count * sizeof(Cluster);
	r_view.tasks = reinterpret_cast<const Task *>(at);
	at += (size_t)h.task_count * sizeof(Task);
	r_view.pages = reinterpret_cast<const PageInfo *>(at);
	at += (size_t)h.page_count * sizeof(PageInfo);
	r_view.deps = reinterpret_cast<const uint32_t *>(at);
	at += (size_t)h.dep_count * sizeof(uint32_t);
	r_view.payload = reinterpret_cast<const uint32_t *>(at);
	// The pages must lie in the payload and hold their vertex lists.
	for (uint32_t i = 0; i < h.page_count; i++) {
		const PageInfo &page = r_view.pages[i];
		if ((uint64_t)page.offset_words + page.size_words > h.payload_words || page.size_words > PAGE_WORDS || page.vertex_count > page.size_words || page.vertex_count > PAGE_VERTICES) {
			return false;
		}
	}
	return true;
}

// A cluster on its way to the blob: its record and its triangles as indices into the surface's vertex buffer.
struct PackCluster {
	Cluster cluster;
	LocalVector<uint32_t> indices;
};

struct PackInfo {
	uint32_t leaf_cluster_count = 0;
	uint32_t level_count = 0;
	uint32_t source_triangle_count = 0;
	uint32_t source_vertex_count = 0;
};

// Orders the clusters by level and, within a level, into tasks, builds the tasks and the payload and writes the blob. The
// clusters must already carry their levels, bounds, LOD spheres and errors.
Vector<uint8_t> pack(LocalVector<PackCluster> &r_clusters, const PackInfo &p_info);

// Reads the triangles of a cluster of a parsed blob back as indices into the surface's vertex buffer.
void unpack_indices(const View &p_view, uint32_t p_cluster, LocalVector<uint32_t> &r_indices);

// Whether the blob is one of the earlier formats that upgrade() reads.
bool is_upgradable(const Vector<uint8_t> &p_data);

// Rewrites a blob of an earlier format in the current one (rebuilding what the new one adds). Empty on failure.
Vector<uint8_t> upgrade(const Vector<uint8_t> &p_data);

} // namespace VirtualGeometry
