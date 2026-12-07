/**************************************************************************/
/*  virtual_geometry_data.cpp                                             */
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

#include "virtual_geometry_data.h"

#include "core/templates/hash_map.h"
#include "core/templates/sort_array.h"

#include <float.h>
#include <math.h>

namespace VirtualGeometry {

namespace {

struct CentroidLess {
	const LocalVector<PackCluster> *clusters = nullptr;
	int axis = 0;
	_FORCE_INLINE_ bool operator()(uint32_t a, uint32_t b) const {
		return (*clusters)[a].cluster.bounds_center[axis] < (*clusters)[b].cluster.bounds_center[axis];
	}
};

struct LevelLess {
	const LocalVector<PackCluster> *clusters = nullptr;
	bool operator()(uint32_t a, uint32_t b) const {
		const uint32_t la = (*clusters)[a].cluster.get_level();
		const uint32_t lb = (*clusters)[b].cluster.get_level();
		return la != lb ? la < lb : a < b;
	}
};

struct TaskBuilder {
	LocalVector<PackCluster> &clusters;
	LocalVector<uint32_t> order; // Cluster indices, in the order the blob stores them.
	LocalVector<Task> tasks;

	explicit TaskBuilder(LocalVector<PackCluster> &p_clusters) :
			clusters(p_clusters) {}

	// The sphere and the error bounds of the clusters at order[begin, end).
	Task make_task(uint32_t p_begin, uint32_t p_end) const {
		float lo[3] = { FLT_MAX, FLT_MAX, FLT_MAX };
		float hi[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
		float min_self = FLT_MAX;
		float max_parent = 0.0f;
		auto extend = [&](const float *p_center, float p_radius) {
			for (int k = 0; k < 3; k++) {
				lo[k] = MIN(lo[k], p_center[k] - p_radius);
				hi[k] = MAX(hi[k], p_center[k] + p_radius);
			}
		};
		for (uint32_t i = p_begin; i < p_end; i++) {
			const Cluster &c = clusters[order[i]].cluster;
			extend(c.bounds_center, c.bounds_radius);
			extend(c.lod_center, c.lod_radius);
			if (c.parent_error < FLT_MAX) {
				extend(c.parent_center, c.parent_radius);
			}
			min_self = MIN(min_self, c.self_error);
			max_parent = MAX(max_parent, c.parent_error);
		}
		Task t;
		for (int k = 0; k < 3; k++) {
			t.center[k] = (lo[k] + hi[k]) * 0.5f;
		}
		float radius = 0.0f;
		auto cover = [&](const float *p_center, float p_radius) {
			const float dx = p_center[0] - t.center[0];
			const float dy = p_center[1] - t.center[1];
			const float dz = p_center[2] - t.center[2];
			radius = MAX(radius, sqrtf(dx * dx + dy * dy + dz * dz) + p_radius);
		};
		for (uint32_t i = p_begin; i < p_end; i++) {
			const Cluster &c = clusters[order[i]].cluster;
			cover(c.bounds_center, c.bounds_radius);
			cover(c.lod_center, c.lod_radius);
			if (c.parent_error < FLT_MAX) {
				cover(c.parent_center, c.parent_radius);
			}
		}
		// A hair of room: the shader measures distances in single precision as well.
		t.radius = radius * 1.0001f + 1e-6f;
		t.min_self_error = min_self;
		t.max_parent_error = max_parent;
		t.first = p_begin;
		t.count = p_end - p_begin;
		return t;
	}

	// Cuts [begin, end) in halves along the longest axis of its cluster centers, at the median, until the pieces fit a task.
	// The pieces come out in order, so each one's clusters are consecutive in `order`.
	void partition(uint32_t p_begin, uint32_t p_end) {
		if (p_end - p_begin <= TASK_MAX_CLUSTERS) {
			tasks.push_back(make_task(p_begin, p_end));
			return;
		}
		float lo[3] = { FLT_MAX, FLT_MAX, FLT_MAX };
		float hi[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
		for (uint32_t i = p_begin; i < p_end; i++) {
			const Cluster &c = clusters[order[i]].cluster;
			for (int k = 0; k < 3; k++) {
				lo[k] = MIN(lo[k], c.bounds_center[k]);
				hi[k] = MAX(hi[k], c.bounds_center[k]);
			}
		}
		int axis = 0;
		for (int k = 1; k < 3; k++) {
			if (hi[k] - lo[k] > hi[axis] - lo[axis]) {
				axis = k;
			}
		}
		// Round the cut to a whole number of tasks' worth, so the pieces fill a workgroup.
		const uint32_t count = p_end - p_begin;
		const uint32_t full = (count + TASK_MAX_CLUSTERS - 1) / TASK_MAX_CLUSTERS;
		const uint32_t mid = p_begin + (full / 2) * TASK_MAX_CLUSTERS;
		SortArray<uint32_t, CentroidLess> sorter;
		sorter.compare.clusters = &clusters;
		sorter.compare.axis = axis;
		sorter.nth_element(p_begin, p_end, mid, order.ptr());
		partition(p_begin, mid);
		partition(mid, p_end);
	}
};

} // namespace

Vector<uint8_t> pack(LocalVector<PackCluster> &r_clusters, const PackInfo &p_info) {
	const uint32_t count = r_clusters.size();
	ERR_FAIL_COND_V(count == 0, Vector<uint8_t>());

	// By level, keeping the order the builder made within one.
	TaskBuilder tb(r_clusters);
	tb.order.resize(count);
	for (uint32_t i = 0; i < count; i++) {
		tb.order[i] = i;
	}
	{
		SortArray<uint32_t, LevelLess> sorter;
		sorter.compare.clusters = &r_clusters;
		sorter.sort(tb.order.ptr(), count);
	}

	{
		uint32_t begin = 0;
		while (begin < count) {
			const uint32_t level = r_clusters[tb.order[begin]].cluster.get_level();
			uint32_t end = begin;
			while (end < count && r_clusters[tb.order[end]].cluster.get_level() == level) {
				end++;
			}
			tb.partition(begin, end);
			begin = end;
		}
	}

	// The compact payload: per cluster a table of its vertices, then its triangles as positions in the table.
	LocalVector<Cluster> ordered;
	LocalVector<uint32_t> payload;
	ordered.resize(count);
	HashMap<uint32_t, uint32_t> local;
	LocalVector<uint32_t> table;
	LocalVector<uint8_t> triangles;
	for (uint32_t i = 0; i < count; i++) {
		const PackCluster &pc = r_clusters[tb.order[i]];
		local.clear();
		table.clear();
		triangles.clear();
		for (uint32_t v : pc.indices) {
			const HashMap<uint32_t, uint32_t>::Iterator found = local.find(v);
			uint32_t position;
			if (found) {
				position = found->value;
			} else {
				position = table.size();
				ERR_FAIL_COND_V_MSG(position >= 256, Vector<uint8_t>(), "A virtual geometry cluster has more than 256 vertices.");
				local.insert(v, position);
				table.push_back(v);
			}
			triangles.push_back((uint8_t)position);
		}
		ERR_FAIL_COND_V_MSG(pc.indices.size() / 3 > 255, Vector<uint8_t>(), "A virtual geometry cluster has more than 255 triangles.");
		Cluster c = pc.cluster;
		c.data_offset = payload.size();
		c.info = Cluster::make_info(pc.indices.size() / 3, table.size(), pc.cluster.get_level());
		c.page = 0;
		c.child_page = NO_PAGE;
		c.reserved[0] = c.reserved[1] = 0;
		for (uint32_t v : table) {
			payload.push_back(v);
		}
		while (triangles.size() % 4) {
			triangles.push_back(0);
		}
		for (uint32_t k = 0; k < triangles.size(); k += 4) {
			payload.push_back((uint32_t)triangles[k] | ((uint32_t)triangles[k + 1] << 8) | ((uint32_t)triangles[k + 2] << 16) | ((uint32_t)triangles[k + 3] << 24));
		}
		ordered[i] = c;
	}

	Header header;
	header.cluster_count = count;
	header.payload_words = payload.size();
	header.leaf_cluster_count = p_info.leaf_cluster_count;
	header.level_count = p_info.level_count;
	header.source_triangle_count = p_info.source_triangle_count;
	header.source_vertex_count = p_info.source_vertex_count;
	header.task_count = tb.tasks.size();

	Vector<uint8_t> out;
	out.resize(sizeof(Header) + (size_t)count * sizeof(Cluster) + (size_t)tb.tasks.size() * sizeof(Task) + (size_t)payload.size() * sizeof(uint32_t));
	uint8_t *w = out.ptrw();
	memcpy(w, &header, sizeof(Header));
	w += sizeof(Header);
	memcpy(w, ordered.ptr(), (size_t)count * sizeof(Cluster));
	w += (size_t)count * sizeof(Cluster);
	memcpy(w, tb.tasks.ptr(), (size_t)tb.tasks.size() * sizeof(Task));
	w += (size_t)tb.tasks.size() * sizeof(Task);
	memcpy(w, payload.ptr(), (size_t)payload.size() * sizeof(uint32_t));
	return out;
}

void unpack_indices(const View &p_view, uint32_t p_cluster, LocalVector<uint32_t> &r_indices) {
	r_indices.clear();
	ERR_FAIL_UNSIGNED_INDEX(p_cluster, p_view.header.cluster_count);
	const Cluster &c = p_view.clusters[p_cluster];
	const uint32_t *table = p_view.payload + c.data_offset;
	const uint8_t *triangles = reinterpret_cast<const uint8_t *>(table + c.get_vertex_count());
	for (uint32_t i = 0; i < c.get_triangle_count() * 3; i++) {
		r_indices.push_back(table[triangles[i]]);
	}
}

bool is_upgradable(const Vector<uint8_t> &p_data) {
	if ((size_t)p_data.size() < 2 * sizeof(uint32_t)) {
		return false;
	}
	uint32_t head[2];
	memcpy(head, p_data.ptr(), sizeof(head));
	return head[0] == MAGIC && head[1] >= 1 && head[1] < VERSION;
}

Vector<uint8_t> upgrade(const Vector<uint8_t> &p_data) {
	if (!is_upgradable(p_data)) {
		return Vector<uint8_t>();
	}
	// Version 1: a 32 byte header (the first eight words of today's), the clusters, the indices.
	struct HeaderV1 {
		uint32_t magic, version, cluster_count, index_count, leaf_cluster_count, level_count, source_triangle_count, source_vertex_count;
	};
	HeaderV1 h;
	if ((size_t)p_data.size() < sizeof(HeaderV1)) {
		return Vector<uint8_t>();
	}
	memcpy(&h, p_data.ptr(), sizeof(h));
	const uint64_t expected = sizeof(HeaderV1) + (uint64_t)h.cluster_count * 64 + (uint64_t)h.index_count * sizeof(uint32_t);
	if (h.version != 1 || expected != (uint64_t)p_data.size() || h.cluster_count == 0) {
		return Vector<uint8_t>();
	}
	// A version 1 cluster: 64 bytes, its indices at `first_index` in a common array, triangle count in 16 bits.
	struct ClusterV1 {
		float bounds_center[3];
		float bounds_radius;
		float lod_center[3];
		float lod_radius;
		float parent_center[3];
		float parent_radius;
		float self_error;
		float parent_error;
		uint32_t first_index;
		uint32_t triangle_count_and_level;
	};
	static_assert(sizeof(ClusterV1) == 64, "Version 1 cluster layout.");
	const uint8_t *cluster_bytes = p_data.ptr() + sizeof(HeaderV1);
	const uint32_t *indices = reinterpret_cast<const uint32_t *>(cluster_bytes + (size_t)h.cluster_count * sizeof(ClusterV1));

	LocalVector<PackCluster> in;
	in.resize(h.cluster_count);
	for (uint32_t i = 0; i < h.cluster_count; i++) {
		ClusterV1 old;
		memcpy(&old, cluster_bytes + (size_t)i * sizeof(ClusterV1), sizeof(ClusterV1));
		const uint64_t first = old.first_index;
		const uint64_t length = (uint64_t)(old.triangle_count_and_level & 0xffff) * 3;
		if (first + length > h.index_count) {
			return Vector<uint8_t>();
		}
		Cluster c = {};
		memcpy(c.bounds_center, old.bounds_center, sizeof(float) * 4);
		memcpy(c.lod_center, old.lod_center, sizeof(float) * 4);
		memcpy(c.parent_center, old.parent_center, sizeof(float) * 4);
		c.self_error = old.self_error;
		c.parent_error = old.parent_error;
		c.info = Cluster::make_info(0, 0, old.triangle_count_and_level >> 16);
		in[i].cluster = c;
		in[i].indices.resize(length);
		for (uint64_t k = 0; k < length; k++) {
			in[i].indices[k] = indices[first + k];
		}
	}
	PackInfo info;
	info.leaf_cluster_count = h.leaf_cluster_count;
	info.level_count = h.level_count;
	info.source_triangle_count = h.source_triangle_count;
	info.source_vertex_count = h.source_vertex_count;
	return pack(in, info);
}

} // namespace VirtualGeometry
