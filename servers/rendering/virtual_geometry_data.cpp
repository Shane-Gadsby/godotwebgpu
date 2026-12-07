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
		uint32_t set_index;
		if (found) {
			set_index = found->value;
		} else {
			set_index = sets.size();
			set_of_key.insert(key, set_index);
			SetInfo info;
			info.key = key;
			info.root = root;
			info.level = c.get_level();
			uint32_t code[3];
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

bool is_upgradable(const Vector<uint8_t> &p_data) {
	if ((size_t)p_data.size() < 2 * sizeof(uint32_t)) {
		return false;
	}
	uint32_t head[2];
	memcpy(head, p_data.ptr(), sizeof(head));
	return head[0] == MAGIC && (head[1] == 1 || head[1] == 4);
}

// Version 4: today's header, clusters and tasks, 32 byte pages without a vertex list, and per cluster a table of 32-bit
// global vertex indices in place of the 16-bit positions.
static Vector<uint8_t> upgrade_v4(const Vector<uint8_t> &p_data) {
	struct PageInfoV4 {
		uint32_t offset_words, size_words, dep_first, dep_count, min_level, max_level, flags, cluster_count;
	};
	static_assert(sizeof(PageInfoV4) == 32, "Version 4 page layout.");
	if ((size_t)p_data.size() < sizeof(Header)) {
		return Vector<uint8_t>();
	}
	Header h;
	memcpy(&h, p_data.ptr(), sizeof(Header));
	const uint64_t expected = sizeof(Header) + (uint64_t)h.cluster_count * sizeof(Cluster) + (uint64_t)h.task_count * sizeof(Task) + (uint64_t)h.page_count * sizeof(PageInfoV4) + (uint64_t)h.dep_count * sizeof(uint32_t) + (uint64_t)h.payload_words * sizeof(uint32_t);
	if (h.version != 4 || expected != (uint64_t)p_data.size() || h.cluster_count == 0) {
		return Vector<uint8_t>();
	}
	const uint8_t *at = p_data.ptr() + sizeof(Header);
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
	uint32_t head[2];
	memcpy(head, p_data.ptr(), sizeof(head));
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

} // namespace VirtualGeometry
