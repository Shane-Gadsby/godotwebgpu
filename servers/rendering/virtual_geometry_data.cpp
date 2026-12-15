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
#include "core/templates/hash_set.h"
#include "core/templates/hashfuncs.h"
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

// The bits of a group's sphere and error: what the clusters it consumed share (as their parent) and the clusters it made
// share (as their own LOD). Equal keys are the same group.
struct SetKey {
	uint32_t v[5];
	bool operator==(const SetKey &p_other) const { return memcmp(v, p_other.v, sizeof(v)) == 0; }
};

struct SetKeyHasher {
	static _FORCE_INLINE_ uint32_t hash(const SetKey &p_key) { return hash_murmur3_buffer(p_key.v, sizeof(p_key.v)); }
};

SetKey make_key(const float *p_center, float p_radius, float p_error) {
	SetKey k;
	memcpy(k.v, p_center, sizeof(float) * 3);
	memcpy(&k.v[3], &p_radius, sizeof(float));
	memcpy(&k.v[4], &p_error, sizeof(float));
	return k;
}

uint32_t morton_part(uint32_t p_x) {
	p_x &= 0x3ff;
	p_x = (p_x | (p_x << 16)) & 0x030000ff;
	p_x = (p_x | (p_x << 8)) & 0x0300f00f;
	p_x = (p_x | (p_x << 4)) & 0x030c30c3;
	p_x = (p_x | (p_x << 2)) & 0x09249249;
	return p_x;
}

struct SetInfo {
	SetKey key;
	bool root = false; // Nothing consumes these clusters.
	uint32_t level = 0;
	uint32_t words = 0;
	uint32_t morton = 0;
	LocalVector<uint32_t> members; // Clusters, in the order they are stored.
	uint32_t page = 0;
};

struct SetOrder {
	const LocalVector<SetInfo> *sets = nullptr;
	bool operator()(uint32_t a, uint32_t b) const {
		const SetInfo &x = (*sets)[a];
		const SetInfo &y = (*sets)[b];
		if (x.level != y.level) {
			return x.level > y.level; // Coarsest first.
		}
		if (x.morton != y.morton) {
			return x.morton < y.morton;
		}
		return a < b;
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

	// The compact payload: per cluster a table of its vertices (global indices here; positions in its page's vertex list in
	// the blob), then its triangles as positions in the table.
	LocalVector<Cluster> ordered;
	LocalVector<LocalVector<uint32_t>> tables; // Each cluster's vertices, global indices.
	LocalVector<LocalVector<uint8_t>> triangle_bytes; // Each cluster's triangles, positions in its table, padded to 4 bytes.
	LocalVector<uint32_t> cluster_words; // What each cluster takes in its page, beside the page's vertex list.
	ordered.resize(count);
	tables.resize(count);
	triangle_bytes.resize(count);
	cluster_words.resize(count);
	HashMap<uint32_t, uint32_t> local;
	for (uint32_t i = 0; i < count; i++) {
		const PackCluster &pc = r_clusters[tb.order[i]];
		local.clear();
		LocalVector<uint32_t> &table = tables[i];
		LocalVector<uint8_t> &triangles = triangle_bytes[i];
		for (uint32_t v : pc.indices) {
			const HashMap<uint32_t, uint32_t>::Iterator found = local.find(v);
			uint32_t position = 0;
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
		while (triangles.size() % 4) {
			triangles.push_back(0);
		}
		Cluster c = pc.cluster;
		c.info = Cluster::make_info(pc.indices.size() / 3, table.size(), pc.cluster.get_level());
		c.data_offset = 0;
		c.page = 0;
		c.child_page = NO_PAGE;
		c.reserved[0] = c.reserved[1] = 0;
		cluster_words[i] = (table.size() + 1) / 2 + triangles.size() / 4;
		ordered[i] = c;
	}

	// The sibling sets: the clusters one group consumed. A cluster nothing consumes is a set of its own.
	LocalVector<SetInfo> sets;
	HashMap<SetKey, uint32_t, SetKeyHasher> set_of_key;
	float lo[3] = { FLT_MAX, FLT_MAX, FLT_MAX };
	float hi[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
	for (uint32_t i = 0; i < count; i++) {
		for (int k = 0; k < 3; k++) {
			lo[k] = MIN(lo[k], ordered[i].bounds_center[k]);
			hi[k] = MAX(hi[k], ordered[i].bounds_center[k]);
		}
	}
	for (uint32_t i = 0; i < count; i++) {
		const Cluster &c = ordered[i];
		SetKey key;
		const bool root = c.parent_error >= FLT_MAX;
		if (root) {
			key.v[0] = i;
			key.v[1] = key.v[2] = key.v[3] = 0;
			key.v[4] = 0xffffffffu; // Not the bits of any error.
		} else {
			key = make_key(c.parent_center, c.parent_radius, c.parent_error);
		}
		const HashMap<SetKey, uint32_t, SetKeyHasher>::Iterator found = set_of_key.find(key);
		uint32_t set_index = 0;
		if (found) {
			set_index = found->value;
		} else {
			set_index = sets.size();
			set_of_key.insert(key, set_index);
			SetInfo info;
			info.key = key;
			info.root = root;
			info.level = c.get_level();
			uint32_t code[3] = {};
			for (int k = 0; k < 3; k++) {
				const float center = root ? c.bounds_center[k] : c.parent_center[k];
				const float span = MAX(hi[k] - lo[k], 1e-20f);
				code[k] = (uint32_t)CLAMP((center - lo[k]) / span * 1023.0f, 0.0f, 1023.0f);
			}
			info.morton = morton_part(code[0]) | (morton_part(code[1]) << 1) | (morton_part(code[2]) << 2);
			sets.push_back(info);
		}
		sets[set_index].members.push_back(i);
		sets[set_index].words += cluster_words[i];
	}

	// Pages: the sets, coarsest first and neighbours together, filled up to the page size.
	LocalVector<uint32_t> set_order;
	set_order.resize(sets.size());
	for (uint32_t i = 0; i < sets.size(); i++) {
		set_order[i] = i;
	}
	{
		SortArray<uint32_t, SetOrder> sorter;
		sorter.compare.sets = &sets;
		sorter.sort(set_order.ptr(), set_order.size());
	}
	// A page is full when its clusters' words and its vertex list together would pass PAGE_WORDS, or its vertex list
	// PAGE_VERTICES.
	LocalVector<PageInfo> pages;
	LocalVector<uint32_t> payload;
	LocalVector<uint32_t> page_first_set; // Per page: its first position in set_order.
	uint32_t page_vertex_count = 0;
	{
		LocalVector<LocalVector<uint32_t>> page_vertices; // Per page, its vertex list (global indices).
		HashMap<uint32_t, uint32_t> page_local; // The open page's vertices: global index to position in its list.
		HashSet<uint32_t> fresh;
		uint32_t used = 0; // Words of clusters in the open page.
		for (uint32_t pos = 0; pos < set_order.size(); pos++) {
			SetInfo &set = sets[set_order[pos]];
			// The vertices the set would add to the open page, and all it has on its own.
			fresh.clear();
			uint32_t own = 0;
			{
				HashSet<uint32_t> all;
				for (uint32_t member : set.members) {
					for (uint32_t v : tables[member]) {
						all.insert(v);
						if (!page_local.has(v)) {
							fresh.insert(v);
						}
					}
				}
				own = all.size();
			}
			ERR_FAIL_COND_V_MSG(set.words + own > PAGE_WORDS || own > PAGE_VERTICES, Vector<uint8_t>(), "A group of virtual geometry clusters does not fit in a page.");
			const uint32_t vertices_open = pages.is_empty() ? 0 : page_vertices[pages.size() - 1].size();
			if (pages.is_empty() || used + set.words + vertices_open + fresh.size() > PAGE_WORDS || vertices_open + fresh.size() > PAGE_VERTICES) {
				PageInfo page = {};
				page.min_level = UINT32_MAX;
				pages.push_back(page);
				page_first_set.push_back(pos);
				page_vertices.push_back(LocalVector<uint32_t>());
				page_local.clear();
				used = 0;
			}
			const uint32_t page_index = pages.size() - 1;
			set.page = page_index;
			PageInfo &page = pages[page_index];
			LocalVector<uint32_t> &list = page_vertices[page_index];
			for (uint32_t member : set.members) {
				for (uint32_t v : tables[member]) {
					if (!page_local.has(v)) {
						page_local.insert(v, list.size());
						list.push_back(v);
					}
				}
				ordered[member].page = page_index;
				ordered[member].data_offset = used; // From the end of the vertex list for now.
				used += cluster_words[member];
				page.cluster_count++;
				page.min_level = MIN(page.min_level, set.level);
				page.max_level = MAX(page.max_level, set.level);
			}
			page.size_words = used;
		}

		// Write the pages: the vertex list (in ascending order, so the loader copying the vertices into the pool reads the
		// vertex arrays forwards), then each cluster's 16-bit table and its triangles.
		for (uint32_t pi = 0; pi < pages.size(); pi++) {
			PageInfo &page = pages[pi];
			LocalVector<uint32_t> &list = page_vertices[pi];
			list.sort();
			page_local.clear();
			for (uint32_t k = 0; k < list.size(); k++) {
				page_local.insert(list[k], k);
			}
			page.offset_words = payload.size();
			page.vertex_count = list.size();
			page.size_words += list.size();
			page_vertex_count += list.size();
			for (uint32_t v : list) {
				payload.push_back(v);
			}
			const uint32_t first = page_first_set[pi];
			const uint32_t last = pi + 1 < pages.size() ? page_first_set[pi + 1] : set_order.size();
			for (uint32_t pos = first; pos < last; pos++) {
				for (uint32_t member : sets[set_order[pos]].members) {
					ordered[member].data_offset += list.size();
					DEV_ASSERT(page.offset_words + ordered[member].data_offset == payload.size());
					const LocalVector<uint32_t> &table = tables[member];
					for (uint32_t k = 0; k < table.size(); k += 2) {
						const uint32_t low = page_local[table[k]];
						const uint32_t high = k + 1 < table.size() ? page_local[table[k + 1]] : 0;
						payload.push_back(low | (high << 16));
					}
					const LocalVector<uint8_t> &triangles = triangle_bytes[member];
					for (uint32_t k = 0; k < triangles.size(); k += 4) {
						payload.push_back((uint32_t)triangles[k] | ((uint32_t)triangles[k + 1] << 8) | ((uint32_t)triangles[k + 2] << 16) | ((uint32_t)triangles[k + 3] << 24));
					}
				}
			}
			DEV_ASSERT(payload.size() == page.offset_words + page.size_words);
			DEV_ASSERT(page.size_words <= PAGE_WORDS);
		}
	}

	// The page of the children of the group that made each cluster, and what each page depends on.
	HashMap<SetKey, LocalVector<uint32_t>, SetKeyHasher> made_by; // Group key to the clusters it made.
	for (uint32_t i = 0; i < count; i++) {
		if (ordered[i].get_level() > 0) {
			made_by[make_key(ordered[i].lod_center, ordered[i].lod_radius, ordered[i].self_error)].push_back(i);
		}
	}
	for (uint32_t i = 0; i < count; i++) {
		Cluster &c = ordered[i];
		if (c.get_level() == 0) {
			continue;
		}
		const HashMap<SetKey, uint32_t, SetKeyHasher>::Iterator found = set_of_key.find(make_key(c.lod_center, c.lod_radius, c.self_error));
		if (found) {
			c.child_page = sets[found->value].page;
		}
	}
	LocalVector<uint32_t> deps;
	for (uint32_t pi = 0; pi < pages.size(); pi++) {
		LocalVector<uint32_t> mine;
		const uint32_t first = page_first_set[pi];
		const uint32_t last = pi + 1 < pages.size() ? page_first_set[pi + 1] : set_order.size();
		for (uint32_t pos = first; pos < last; pos++) {
			const SetInfo &set = sets[set_order[pos]];
			if (set.root) {
				continue;
			}
			const HashMap<SetKey, LocalVector<uint32_t>, SetKeyHasher>::Iterator made = made_by.find(set.key);
			if (!made) {
				continue;
			}
			for (uint32_t output : made->value) {
				const uint32_t dep = ordered[output].page;
				if (dep != pi && !mine.has(dep)) {
					mine.push_back(dep);
				}
			}
		}
		mine.sort();
		pages[pi].dep_first = deps.size();
		pages[pi].dep_count = mine.size();
		for (uint32_t d : mine) {
			ERR_FAIL_COND_V_MSG(d > pi, Vector<uint8_t>(), "A virtual geometry page depends on a later page.");
			deps.push_back(d);
		}
	}

	// The coarsest pages are always resident: those with a cluster nothing replaces, and the pages before them up to a
	// sixteenth of the payload.
	{
		uint32_t root_words = 0;
		for (uint32_t pi = 0; pi < pages.size(); pi++) {
			const uint32_t first = page_first_set[pi];
			const uint32_t last = pi + 1 < pages.size() ? page_first_set[pi + 1] : set_order.size();
			bool has_root = false;
			for (uint32_t pos = first; pos < last; pos++) {
				has_root = has_root || sets[set_order[pos]].root;
			}
			if (has_root) {
				pages[pi].flags |= PAGE_FLAG_PINNED;
				root_words += pages[pi].size_words;
			}
		}
		const uint32_t keep = MAX(root_words, (uint32_t)payload.size() / 16);
		uint32_t pinned = 0;
		for (uint32_t pi = 0; pi < pages.size() && pinned + pages[pi].size_words <= keep; pi++) {
			pages[pi].flags |= PAGE_FLAG_PINNED;
			pinned += pages[pi].size_words;
		}
	}

	Header header;
	header.cluster_count = count;
	header.payload_words = payload.size();
	header.leaf_cluster_count = p_info.leaf_cluster_count;
	header.level_count = p_info.level_count;
	header.source_triangle_count = p_info.source_triangle_count;
	header.source_vertex_count = p_info.source_vertex_count;
	header.task_count = tb.tasks.size();
	header.page_count = pages.size();
	header.dep_count = deps.size();
	header.page_vertex_count = page_vertex_count;

	Vector<uint8_t> out;
	out.resize(sizeof(Header) + (size_t)count * sizeof(Cluster) + (size_t)tb.tasks.size() * sizeof(Task) + (size_t)pages.size() * sizeof(PageInfo) + (size_t)deps.size() * sizeof(uint32_t) + (size_t)payload.size() * sizeof(uint32_t));
	uint8_t *w = out.ptrw();
	memcpy(w, &header, sizeof(Header));
	w += sizeof(Header);
	memcpy(w, ordered.ptr(), (size_t)count * sizeof(Cluster));
	w += (size_t)count * sizeof(Cluster);
	memcpy(w, tb.tasks.ptr(), (size_t)tb.tasks.size() * sizeof(Task));
	w += (size_t)tb.tasks.size() * sizeof(Task);
	memcpy(w, pages.ptr(), (size_t)pages.size() * sizeof(PageInfo));
	w += (size_t)pages.size() * sizeof(PageInfo);
	if (deps.size()) {
		memcpy(w, deps.ptr(), (size_t)deps.size() * sizeof(uint32_t));
		w += (size_t)deps.size() * sizeof(uint32_t);
	}
	memcpy(w, payload.ptr(), (size_t)payload.size() * sizeof(uint32_t));
	return out;
}

void unpack_indices(const View &p_view, uint32_t p_cluster, LocalVector<uint32_t> &r_indices) {
	r_indices.clear();
	ERR_FAIL_UNSIGNED_INDEX(p_cluster, p_view.header.cluster_count);
	const Cluster &c = p_view.clusters[p_cluster];
	const uint32_t *page = p_view.payload + p_view.pages[c.page].offset_words;
	const uint32_t *table = page + c.data_offset; // Two 16-bit positions in the page's vertex list a word, the first low.
	const uint8_t *triangles = reinterpret_cast<const uint8_t *>(table + (c.get_vertex_count() + 1) / 2);
	for (uint32_t i = 0; i < c.get_triangle_count() * 3; i++) {
		const uint32_t local = triangles[i];
		const uint32_t position = (table[local >> 1] >> ((local & 1) * 16)) & 0xffff;
		r_indices.push_back(page[position]);
	}
}

bool can_rebuild_index_data(const View &p_view, uint32_t p_index_count, uint32_t p_vertex_count) {
	if (!p_view.is_valid() || !p_view.has_payload() || p_index_count == 0 || p_index_count % 3 != 0 || p_vertex_count == 0 || p_view.header.leaf_cluster_count > p_view.header.cluster_count) {
		return false;
	}
	uint64_t indices = 0;
	for (uint32_t i = 0; i < p_view.header.leaf_cluster_count; i++) {
		if (p_view.clusters[i].get_level() != 0) {
			return false; // The leaves come first; a blob that says otherwise is not read.
		}
		indices += (uint64_t)p_view.clusters[i].get_triangle_count() * 3;
	}
	return indices == p_index_count;
}

bool rebuild_index_data(const View &p_view, uint32_t p_index_count, uint32_t p_vertex_count, Vector<uint8_t> &r_index_data) {
	if (!can_rebuild_index_data(p_view, p_index_count, p_vertex_count)) {
		return false;
	}
	const bool is_index_16 = p_vertex_count <= 65536;
	r_index_data.resize((uint64_t)p_index_count * (is_index_16 ? 2 : 4));
	uint8_t *out = r_index_data.ptrw();
	LocalVector<uint32_t> cluster;
	uint64_t at = 0;
	for (uint32_t i = 0; i < p_view.header.leaf_cluster_count; i++) {
		unpack_indices(p_view, i, cluster);
		for (uint32_t index : cluster) {
			if (index >= p_vertex_count) {
				r_index_data.clear();
				return false;
			}
			if (is_index_16) {
				const uint16_t value = (uint16_t)index;
				memcpy(out + at * 2, &value, 2);
			} else {
				memcpy(out + at * 4, &index, 4);
			}
			at++;
		}
	}
	return at == p_index_count;
}

bool is_upgradable(const Vector<uint8_t> &p_data) {
	if ((size_t)p_data.size() < 2 * sizeof(uint32_t)) {
		return false;
	}
	uint32_t head[2] = {};
	memcpy(head, p_data.ptr(), sizeof(head));
	return head[0] == MAGIC && (head[1] == 1 || head[1] == 4 || head[1] == 5);
}

// Version 5: today's layout with the 48 byte header (no flags, no page file reference).
static Vector<uint8_t> upgrade_v5(const Vector<uint8_t> &p_data) {
	if ((size_t)p_data.size() < sizeof(HeaderV5)) {
		return Vector<uint8_t>();
	}
	HeaderV5 old;
	memcpy((void *)&old, p_data.ptr(), sizeof(HeaderV5));
	const uint64_t expected = sizeof(HeaderV5) + (uint64_t)old.cluster_count * sizeof(Cluster) + (uint64_t)old.task_count * sizeof(Task) + (uint64_t)old.page_count * sizeof(PageInfo) + (uint64_t)old.dep_count * sizeof(uint32_t) + (uint64_t)old.payload_words * sizeof(uint32_t);
	if (old.version != 5 || expected != (uint64_t)p_data.size() || old.cluster_count == 0) {
		return Vector<uint8_t>();
	}
	Header h;
	memcpy((void *)&h, &old, sizeof(HeaderV5)); // The first twelve words are the same.
	h.version = VERSION;
	h.flags = 0;
	h.source_size = 0;
	Vector<uint8_t> out;
	out.resize(p_data.size() - sizeof(HeaderV5) + sizeof(Header));
	memcpy(out.ptrw(), &h, sizeof(Header));
	memcpy(out.ptrw() + sizeof(Header), p_data.ptr() + sizeof(HeaderV5), p_data.size() - sizeof(HeaderV5));
	View view;
	if (!parse(out, view)) {
		return Vector<uint8_t>();
	}
	return out;
}

// Version 4: the version 5 header, clusters and tasks, 32 byte pages without a vertex list, and per cluster a table of 32-bit
// global vertex indices in place of the 16-bit positions.
static Vector<uint8_t> upgrade_v4(const Vector<uint8_t> &p_data) {
	struct PageInfoV4 {
		uint32_t offset_words, size_words, dep_first, dep_count, min_level, max_level, flags, cluster_count;
	};
	static_assert(sizeof(PageInfoV4) == 32, "Version 4 page layout.");
	if ((size_t)p_data.size() < sizeof(HeaderV5)) {
		return Vector<uint8_t>();
	}
	HeaderV5 h;
	memcpy((void *)&h, p_data.ptr(), sizeof(HeaderV5));
	const uint64_t expected = sizeof(HeaderV5) + (uint64_t)h.cluster_count * sizeof(Cluster) + (uint64_t)h.task_count * sizeof(Task) + (uint64_t)h.page_count * sizeof(PageInfoV4) + (uint64_t)h.dep_count * sizeof(uint32_t) + (uint64_t)h.payload_words * sizeof(uint32_t);
	if (h.version != 4 || expected != (uint64_t)p_data.size() || h.cluster_count == 0) {
		return Vector<uint8_t>();
	}
	const uint8_t *at = p_data.ptr() + sizeof(HeaderV5);
	const uint8_t *cluster_bytes = at;
	at += (size_t)h.cluster_count * sizeof(Cluster) + (size_t)h.task_count * sizeof(Task);
	const uint8_t *page_bytes = at;
	at += (size_t)h.page_count * sizeof(PageInfoV4) + (size_t)h.dep_count * sizeof(uint32_t);
	const uint32_t *payload = reinterpret_cast<const uint32_t *>(at);

	LocalVector<PackCluster> in;
	in.resize(h.cluster_count);
	for (uint32_t i = 0; i < h.cluster_count; i++) {
		Cluster c;
		memcpy(&c, cluster_bytes + (size_t)i * sizeof(Cluster), sizeof(Cluster));
		if (c.page >= h.page_count) {
			return Vector<uint8_t>();
		}
		PageInfoV4 page;
		memcpy(&page, page_bytes + (size_t)c.page * sizeof(PageInfoV4), sizeof(PageInfoV4));
		const uint32_t vertices = c.get_vertex_count();
		const uint32_t triangles = c.get_triangle_count();
		const uint64_t start = (uint64_t)page.offset_words + c.data_offset;
		if (start + vertices + (triangles * 3 + 3) / 4 > h.payload_words) {
			return Vector<uint8_t>();
		}
		const uint32_t *table = payload + start;
		const uint8_t *positions = reinterpret_cast<const uint8_t *>(table + vertices);
		in[i].indices.resize(triangles * 3);
		for (uint32_t k = 0; k < triangles * 3; k++) {
			if (positions[k] >= vertices) {
				return Vector<uint8_t>();
			}
			in[i].indices[k] = table[positions[k]];
		}
		c.info = Cluster::make_info(0, 0, c.get_level());
		in[i].cluster = c;
	}
	PackInfo info;
	info.leaf_cluster_count = h.leaf_cluster_count;
	info.level_count = h.level_count;
	info.source_triangle_count = h.source_triangle_count;
	info.source_vertex_count = h.source_vertex_count;
	return pack(in, info);
}

Vector<uint8_t> upgrade(const Vector<uint8_t> &p_data) {
	if (!is_upgradable(p_data)) {
		return Vector<uint8_t>();
	}
	uint32_t head[2] = {};
	memcpy(head, p_data.ptr(), sizeof(head));
	if (head[1] == 5) {
		return upgrade_v5(p_data);
	}
	if (head[1] == 4) {
		return upgrade_v4(p_data);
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

// Page files.

static uint64_t hash64(const uint8_t *p_data, uint64_t p_size, uint64_t p_prev) {
	uint32_t a = (uint32_t)p_prev;
	uint32_t b = (uint32_t)(p_prev >> 32);
	const uint64_t chunk = 1 << 30;
	for (uint64_t at = 0; at < p_size; at += chunk) {
		const int n = (int)MIN(chunk, p_size - at);
		a = hash_murmur3_buffer(p_data + at, n, a);
		b = hash_murmur3_buffer(p_data + at, n, b ^ 0x9e3779b9u);
	}
	return ((uint64_t)b << 32) | a;
}

// The bytes of a blob before its SourceRef: the header, the tables and, when it has it, the payload.
static uint64_t content_size(const View &p_view) {
	const Header &h = p_view.header;
	return sizeof(Header) + (uint64_t)h.cluster_count * sizeof(Cluster) + (uint64_t)h.task_count * sizeof(Task) + (uint64_t)h.page_count * sizeof(PageInfo) + (uint64_t)h.dep_count * sizeof(uint32_t) + (p_view.has_payload() ? (uint64_t)h.payload_words * sizeof(uint32_t) : 0);
}

uint64_t blob_hash(const Vector<uint8_t> &p_blob) {
	View view;
	if (!parse(p_blob, view) || !view.has_payload()) {
		return 0;
	}
	Header h = view.header;
	h.flags = 0;
	h.source_size = 0;
	const uint64_t hash = hash64(reinterpret_cast<const uint8_t *>(&h), sizeof(Header), 0x5647454f);
	return hash64(p_blob.ptr() + sizeof(Header), content_size(view) - sizeof(Header), hash);
}

uint64_t vertex_data_hash(const uint8_t *p_vertex_data, uint64_t p_vertex_size, const uint8_t *p_attribute_data, uint64_t p_attribute_size) {
	const uint64_t sample = 64 * 1024;
	uint64_t hash = 0x5647504655ull;
	const uint8_t *arrays[2] = { p_vertex_data, p_attribute_data };
	const uint64_t sizes[2] = { p_vertex_size, p_attribute_size };
	for (int i = 0; i < 2; i++) {
		const uint64_t size = sizes[i];
		hash = hash64(reinterpret_cast<const uint8_t *>(&size), sizeof(size), hash);
		const uint64_t head = MIN(size, sample);
		hash = hash64(arrays[i], head, hash);
		if (size > head) {
			const uint64_t tail = MIN(size - head, sample);
			hash = hash64(arrays[i] + size - tail, tail, hash);
		}
	}
	return hash;
}

Vector<uint8_t> without_source(const Vector<uint8_t> &p_blob) {
	View view;
	if (!parse(p_blob, view) || !view.has_payload()) {
		return Vector<uint8_t>();
	}
	if (!view.source) {
		return p_blob;
	}
	Vector<uint8_t> out;
	out.resize(content_size(view));
	memcpy(out.ptrw(), p_blob.ptr(), out.size());
	Header h = view.header;
	h.flags = 0;
	h.source_size = 0;
	memcpy(out.ptrw(), &h, sizeof(Header));
	return out;
}

Vector<uint8_t> with_source(const Vector<uint8_t> &p_blob, const String &p_path, uint64_t p_section_offset, uint64_t p_section_size, uint64_t p_hash) {
	const Vector<uint8_t> base = without_source(p_blob);
	if (base.is_empty()) {
		return Vector<uint8_t>();
	}
	const CharString path = p_path.utf8();
	SourceRef source = {};
	source.hash = p_hash;
	source.section_offset = p_section_offset;
	source.section_size = p_section_size;
	source.path_bytes = path.length();
	const uint32_t source_size = (sizeof(SourceRef) + source.path_bytes + 3) & ~3u;
	Vector<uint8_t> out;
	out.resize_initialized(base.size() + source_size);
	uint8_t *w = out.ptrw();
	memcpy(w, base.ptr(), base.size());
	Header h;
	memcpy(&h, w, sizeof(Header));
	h.source_size = source_size;
	memcpy(w, &h, sizeof(Header));
	memcpy(w + base.size(), &source, sizeof(SourceRef));
	memcpy(w + base.size() + sizeof(SourceRef), path.get_data(), source.path_bytes);
	return out;
}

Vector<uint8_t> without_payload(const Vector<uint8_t> &p_blob) {
	View view;
	if (!parse(p_blob, view) || !view.source) {
		return Vector<uint8_t>();
	}
	if (!view.has_payload()) {
		return p_blob;
	}
	const uint64_t meta = content_size(view) - (uint64_t)view.header.payload_words * sizeof(uint32_t);
	Vector<uint8_t> out;
	out.resize(meta + view.header.source_size);
	memcpy(out.ptrw(), p_blob.ptr(), meta);
	memcpy(out.ptrw() + meta, view.source, view.header.source_size);
	Header h = view.header;
	h.flags |= HEADER_FLAG_PAYLOAD_EXTERNAL;
	memcpy(out.ptrw(), &h, sizeof(Header));
	return out;
}

Vector<uint8_t> with_payload(const Vector<uint8_t> &p_blob, const uint32_t *p_payload) {
	View view;
	if (!parse(p_blob, view) || view.has_payload()) {
		return Vector<uint8_t>();
	}
	const uint64_t meta = content_size(view);
	const uint64_t payload_bytes = (uint64_t)view.header.payload_words * sizeof(uint32_t);
	Vector<uint8_t> out;
	out.resize(meta + payload_bytes + view.header.source_size);
	uint8_t *w = out.ptrw();
	memcpy(w, p_blob.ptr(), meta);
	memcpy(w + meta, p_payload, payload_bytes);
	memcpy(w + meta + payload_bytes, view.source, view.header.source_size);
	Header h = view.header;
	h.flags &= ~HEADER_FLAG_PAYLOAD_EXTERNAL;
	memcpy(w, &h, sizeof(Header));
	return out;
}

static uint64_t padded(uint64_t p_size) {
	return (p_size + 3) & ~(uint64_t)3;
}

static bool store_padded(const Ref<FileAccess> &p_file, const uint8_t *p_data, uint64_t p_size) {
	static const uint8_t zeros[4] = {};
	if (p_size && !p_file->store_buffer(p_data, p_size)) {
		return false;
	}
	const uint64_t pad = padded(p_size) - p_size;
	return pad == 0 || p_file->store_buffer(zeros, pad);
}

// Copies the vertices a list names out of a block of p_stride bytes a vertex.
static void gather_block(uint8_t *r_out, const uint8_t *p_block, uint64_t p_stride, const uint32_t *p_list, uint32_t p_count) {
	for (uint32_t k = 0; k < p_count; k++) {
		memcpy(r_out + (size_t)k * p_stride, p_block + (size_t)p_list[k] * p_stride, p_stride);
	}
}

Vector<uint8_t> write_page_file_section(const Ref<FileAccess> &p_file, const String &p_path, const PageFileSurface &p_surface) {
	ERR_FAIL_COND_V(p_file.is_null(), Vector<uint8_t>());
	const Vector<uint8_t> blob = without_source(p_surface.blob);
	View view;
	ERR_FAIL_COND_V_MSG(blob.is_empty() || !parse(blob, view) || !view.is_valid(), Vector<uint8_t>(), "Virtual geometry page file: the surface's data is not valid (or has no payload).");
	const uint64_t vertex_count = p_surface.vertex_count;
	const uint64_t ps = p_surface.position_stride;
	const uint64_t ns = p_surface.normal_stride;
	const uint64_t as = p_surface.attribute_stride;
	ERR_FAIL_COND_V_MSG(vertex_count != view.header.source_vertex_count, Vector<uint8_t>(), "Virtual geometry page file: the data was built for another vertex count.");
	ERR_FAIL_COND_V_MSG((uint64_t)p_surface.vertex_data.size() < vertex_count * (ps + ns) || (uint64_t)p_surface.attribute_data.size() < vertex_count * as, Vector<uint8_t>(), "Virtual geometry page file: the surface's arrays are smaller than its format says.");
	ERR_FAIL_COND_V((ps | ns | as) & 3, Vector<uint8_t>());
	for (uint32_t i = 0; i < view.header.page_count; i++) {
		const uint32_t *list = view.payload + view.pages[i].offset_words;
		for (uint32_t k = 0; k < view.pages[i].vertex_count; k++) {
			ERR_FAIL_COND_V_MSG(list[k] >= vertex_count, Vector<uint8_t>(), "Virtual geometry page file: a page names a vertex the surface does not have.");
		}
	}
	const uint64_t start = p_file->get_position();
	ERR_FAIL_COND_V(start & 3, Vector<uint8_t>());

	PageFileHeader header;
	header.hash = blob_hash(blob);
	header.format = p_surface.format;
	header.vertex_hash = vertex_data_hash(p_surface.vertex_data.ptr(), p_surface.vertex_data.size(), p_surface.attribute_data.ptr(), p_surface.attribute_data.size());
	header.vertex_count = vertex_count;
	header.page_count = view.header.page_count;
	header.position_stride = ps;
	header.normal_stride = ns;
	header.attribute_stride = as;
	header.index_count = p_surface.index_count;
	header.lod_count = p_surface.lods.size();
	LocalVector<PageFileEntry> entries;
	entries.resize(view.header.page_count);
	uint64_t at = sizeof(PageFileHeader) + (uint64_t)entries.size() * sizeof(PageFileEntry);
	uint64_t largest = 0;
	for (uint32_t i = 0; i < entries.size(); i++) {
		entries[i].offset = at;
		entries[i].payload_words = view.pages[i].size_words;
		entries[i].vertex_count = view.pages[i].vertex_count;
		const uint64_t size = (uint64_t)entries[i].payload_words * 4 + (uint64_t)entries[i].vertex_count * (ps + ns + as);
		largest = MAX(largest, size);
		at += size; // Strides are multiples of four, so every record starts on one.
	}
	header.arrays_offset = at;

	bool ok = p_file->store_buffer(reinterpret_cast<const uint8_t *>(&header), sizeof(header));
	ok = ok && p_file->store_buffer(reinterpret_cast<const uint8_t *>(entries.ptr()), (uint64_t)entries.size() * sizeof(PageFileEntry));
	LocalVector<uint8_t> record;
	record.resize(largest);
	const uint8_t *positions = p_surface.vertex_data.ptr();
	const uint8_t *normals = positions + vertex_count * ps;
	const uint8_t *attributes = p_surface.attribute_data.ptr();
	for (uint32_t i = 0; i < entries.size() && ok; i++) {
		const PageInfo &page = view.pages[i];
		const uint32_t *list = view.payload + page.offset_words;
		uint8_t *w = record.ptr();
		memcpy(w, list, (size_t)page.size_words * 4);
		w += (size_t)page.size_words * 4;
		gather_block(w, positions, ps, list, page.vertex_count);
		w += (size_t)page.vertex_count * ps;
		gather_block(w, normals, ns, list, page.vertex_count);
		w += (size_t)page.vertex_count * ns;
		gather_block(w, attributes, as, list, page.vertex_count);
		w += (size_t)page.vertex_count * as;
		ok = p_file->store_buffer(record.ptr(), w - record.ptr());
	}

	const uint64_t sizes[3] = { (uint64_t)p_surface.vertex_data.size(), (uint64_t)p_surface.attribute_data.size(), (uint64_t)p_surface.index_data.size() };
	ok = ok && p_file->store_buffer(reinterpret_cast<const uint8_t *>(sizes), sizeof(sizes));
	ok = ok && store_padded(p_file, p_surface.vertex_data.ptr(), sizes[0]);
	ok = ok && store_padded(p_file, p_surface.attribute_data.ptr(), sizes[1]);
	ok = ok && store_padded(p_file, p_surface.index_data.ptr(), sizes[2]);
	for (const PageFileSurface::LOD &lod : p_surface.lods) {
		const uint32_t size = lod.index_data.size();
		ok = ok && p_file->store_buffer(reinterpret_cast<const uint8_t *>(&lod.edge_length), sizeof(float));
		ok = ok && p_file->store_buffer(reinterpret_cast<const uint8_t *>(&size), sizeof(uint32_t));
		ok = ok && store_padded(p_file, lod.index_data.ptr(), size);
	}
	ERR_FAIL_COND_V_MSG(!ok || p_file->get_error() != OK, Vector<uint8_t>(), "Virtual geometry page file: writing failed.");
	return with_source(blob, p_path, start, p_file->get_position() - start, header.hash);
}

bool PageFile::open(const View &p_view, uint64_t p_format, uint64_t p_vertex_hash, bool p_check_vertex_hash) {
	if (!p_view.source || !p_view.is_valid()) {
		return false;
	}
	path = p_view.get_source_path();
	section_offset = p_view.source->section_offset;
	section_size = p_view.source->section_size;
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	if (f.is_null() || f->get_length() < section_offset + section_size || section_size < sizeof(PageFileHeader)) {
		return false;
	}
	f->seek(section_offset);
	if (f->get_buffer(reinterpret_cast<uint8_t *>(&header), sizeof(header)) != sizeof(header)) {
		return false;
	}
	if (header.magic != PAGE_FILE_MAGIC || header.version != PAGE_FILE_VERSION || header.hash != p_view.source->hash || header.format != p_format || (p_check_vertex_hash && header.vertex_hash != p_vertex_hash) || header.vertex_count != p_view.header.source_vertex_count || header.page_count != p_view.header.page_count) {
		return false;
	}
	if ((header.position_stride | header.normal_stride | header.attribute_stride) & 3) {
		return false;
	}
	entries.resize(header.page_count);
	const uint64_t table_bytes = (uint64_t)entries.size() * sizeof(PageFileEntry);
	if (sizeof(PageFileHeader) + table_bytes > section_size || f->get_buffer(reinterpret_cast<uint8_t *>(entries.ptr()), table_bytes) != table_bytes) {
		return false;
	}
	for (uint32_t i = 0; i < entries.size(); i++) {
		const PageInfo &page = p_view.pages[i];
		if (entries[i].payload_words != page.size_words || entries[i].vertex_count != page.vertex_count || entries[i].offset + get_record_size(i) > header.arrays_offset || (entries[i].offset & 3)) {
			return false;
		}
	}
	if (header.arrays_offset + 3 * sizeof(uint64_t) > section_size) {
		return false;
	}
	// The sizes of the arrays (and of the LODs, by hopping over their data), for a surface that holds none of them.
	f->seek(section_offset + header.arrays_offset);
	uint64_t sizes[3] = {};
	if (f->get_buffer(reinterpret_cast<uint8_t *>(sizes), sizeof(sizes)) != sizeof(sizes) || padded(sizes[0]) + padded(sizes[1]) + padded(sizes[2]) > section_size) {
		return false;
	}
	vertex_bytes = sizes[0];
	attribute_bytes = sizes[1];
	index_bytes = sizes[2];
	uint64_t at = section_offset + header.arrays_offset + sizeof(sizes) + padded(sizes[0]) + padded(sizes[1]) + padded(sizes[2]);
	lod_sizes.clear();
	for (uint32_t i = 0; i < header.lod_count; i++) {
		LODSize lod;
		f->seek(at);
		if (f->get_buffer(reinterpret_cast<uint8_t *>(&lod.edge_length), sizeof(float)) != sizeof(float) || f->get_buffer(reinterpret_cast<uint8_t *>(&lod.bytes), sizeof(uint32_t)) != sizeof(uint32_t) || lod.bytes > section_size) {
			return false;
		}
		lod_sizes.push_back(lod);
		at += sizeof(float) + sizeof(uint32_t) + padded(lod.bytes);
	}
	return at <= section_offset + section_size;
}

Ref<FileAccess> PageFile::open_for_read() const {
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	if (f.is_null()) {
		return Ref<FileAccess>();
	}
	f->seek(section_offset);
	PageFileHeader check;
	if (f->get_buffer(reinterpret_cast<uint8_t *>(&check), sizeof(check)) != sizeof(check) || check.magic != header.magic || check.hash != header.hash) {
		return Ref<FileAccess>();
	}
	return f;
}

bool PageFile::read_record(const Ref<FileAccess> &p_file, uint32_t p_page, uint64_t p_bytes, uint8_t *r_out) const {
	ERR_FAIL_UNSIGNED_INDEX_V(p_page, entries.size(), false);
	ERR_FAIL_COND_V(p_bytes > get_record_size(p_page), false);
	p_file->seek(section_offset + entries[p_page].offset);
	return p_file->get_buffer(r_out, p_bytes) == p_bytes;
}

static bool read_padded(const Ref<FileAccess> &p_file, uint64_t p_size, Vector<uint8_t> &r_data) {
	r_data.resize(p_size);
	if (p_size && p_file->get_buffer(r_data.ptrw(), p_size) != p_size) {
		return false;
	}
	p_file->seek(p_file->get_position() + (padded(p_size) - p_size));
	return true;
}

bool PageFile::arrays_match(uint32_t p_vertex_count, uint32_t p_index_count) const {
	const uint64_t index_size = p_vertex_count <= 65536 ? 2 : 4;
	if (vertex_bytes != (uint64_t)(header.position_stride + header.normal_stride) * p_vertex_count || attribute_bytes != (uint64_t)header.attribute_stride * p_vertex_count || index_bytes != (uint64_t)p_index_count * index_size) {
		return false;
	}
	for (const LODSize &lod : lod_sizes) {
		if (lod.bytes > index_bytes || lod.bytes % index_size != 0) {
			return false;
		}
	}
	return true;
}

bool PageFile::read_arrays(PageFileArrays &r_arrays) const {
	Ref<FileAccess> f = open_for_read();
	if (f.is_null()) {
		return false;
	}
	f->seek(section_offset + header.arrays_offset);
	uint64_t sizes[3] = {};
	if (f->get_buffer(reinterpret_cast<uint8_t *>(sizes), sizeof(sizes)) != sizeof(sizes) || padded(sizes[0]) + padded(sizes[1]) + padded(sizes[2]) > section_size) {
		return false;
	}
	if (!read_padded(f, sizes[0], r_arrays.vertex_data) || !read_padded(f, sizes[1], r_arrays.attribute_data) || !read_padded(f, sizes[2], r_arrays.index_data)) {
		return false;
	}
	r_arrays.lods.clear();
	for (uint32_t i = 0; i < header.lod_count; i++) {
		PageFileSurface::LOD lod;
		uint32_t size = 0;
		if (f->get_buffer(reinterpret_cast<uint8_t *>(&lod.edge_length), sizeof(float)) != sizeof(float) || f->get_buffer(reinterpret_cast<uint8_t *>(&size), sizeof(uint32_t)) != sizeof(uint32_t) || size > section_size) {
			return false;
		}
		if (!read_padded(f, size, lod.index_data)) {
			return false;
		}
		r_arrays.lods.push_back(lod);
	}
	return f->get_position() <= section_offset + section_size;
}

bool PageFile::read_payload(const View &p_view, LocalVector<uint32_t> &r_payload) const {
	Ref<FileAccess> f = open_for_read();
	if (f.is_null()) {
		return false;
	}
	r_payload.resize(p_view.header.payload_words);
	for (uint32_t i = 0; i < entries.size(); i++) {
		const PageInfo &page = p_view.pages[i];
		if ((uint64_t)page.offset_words + page.size_words > r_payload.size() || !read_record(f, i, (uint64_t)page.size_words * 4, reinterpret_cast<uint8_t *>(r_payload.ptr() + page.offset_words))) {
			return false;
		}
	}
	return true;
}

bool is_external(const Vector<uint8_t> &p_blob) {
	View view;
	return !p_blob.is_empty() && parse(p_blob, view) && view.source && !view.has_payload();
}

bool check_external(const Vector<uint8_t> &p_blob, uint64_t p_format, uint32_t p_vertex_count, uint32_t p_index_count) {
	View view;
	if (p_blob.is_empty() || !parse(p_blob, view) || !view.source || view.has_payload() || !view.is_valid() || view.header.source_vertex_count != p_vertex_count) {
		return false;
	}
	PageFile file;
	return file.open(view, p_format, 0, false) && file.arrays_match(p_vertex_count, p_index_count);
}

bool read_external(const Vector<uint8_t> &p_blob, uint64_t p_format, uint32_t p_vertex_count, uint32_t p_index_count, Vector<uint8_t> &r_blob, PageFileArrays &r_arrays) {
	View view;
	if (p_blob.is_empty() || !parse(p_blob, view) || !view.source || view.has_payload() || !view.is_valid() || view.header.source_vertex_count != p_vertex_count) {
		return false;
	}
	PageFile file;
	LocalVector<uint32_t> payload;
	if (!file.open(view, p_format, 0, false) || !file.arrays_match(p_vertex_count, p_index_count) || !file.read_arrays(r_arrays) || !file.read_payload(view, payload)) {
		return false;
	}
	r_blob = with_payload(p_blob, payload.ptr());
	return !r_blob.is_empty();
}

} // namespace VirtualGeometry
