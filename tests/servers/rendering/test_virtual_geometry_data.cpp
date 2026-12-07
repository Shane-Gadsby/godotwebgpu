/**************************************************************************/
/*  test_virtual_geometry_data.cpp                                        */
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

TEST_FORCE_LINK(test_virtual_geometry_data)

#include "core/templates/hash_set.h"
#include "servers/rendering/virtual_geometry_data.h"

#include <float.h>

namespace TestVirtualGeometryData {

using namespace VirtualGeometry;

// A small DAG: `leaves` clusters at level 0, then each level groups its clusters four at a time and a group makes two clusters
// for the next, until one level is left. Every cluster gets a unique centre (so a test can find it again after the pack
// reorders them), the group's sphere and error as the parent of what the group consumed and the LOD of what it made, and
// triangles over its own range of vertices.
struct Dag {
	LocalVector<PackCluster> clusters;
	LocalVector<uint32_t> group_of_input; // The group that consumed each cluster (UINT32_MAX for roots).
	uint32_t level_count = 0;
};

static Dag make_dag(uint32_t p_leaves) {
	Dag dag;
	uint32_t next_vertex = 0;
	uint32_t next_group = 0;
	LocalVector<uint32_t> current;

	auto add_cluster = [&](uint32_t p_level, uint32_t p_group_made, float p_made_error) {
		PackCluster pc;
		Cluster &c = pc.cluster;
		memset(&c, 0, sizeof(Cluster));
		const float x = (float)dag.clusters.size();
		c.bounds_center[0] = x;
		c.bounds_center[1] = (float)p_level;
		c.bounds_radius = 0.5f;
		if (p_level == 0) {
			memcpy(c.lod_center, c.bounds_center, sizeof(float) * 3);
			c.lod_radius = 0.5f;
			c.self_error = 0.0f;
		} else {
			c.lod_center[0] = (float)p_group_made;
			c.lod_center[1] = 100.0f;
			c.lod_radius = 2.0f + (float)p_level;
			c.self_error = p_made_error;
		}
		c.parent_error = FLT_MAX;
		c.info = Cluster::make_info(0, 0, p_level);
		// 30 triangles on up to 20 vertices of its own, so a cluster's table is not just a range.
		for (int t = 0; t < 30; t++) {
			pc.indices.push_back(next_vertex + (uint32_t)((t * 7) % 20));
			pc.indices.push_back(next_vertex + (uint32_t)((t * 3 + 1) % 20));
			pc.indices.push_back(next_vertex + (uint32_t)((t * 11 + 2) % 20));
		}
		next_vertex += 20;
		dag.clusters.push_back(pc);
		dag.group_of_input.push_back(UINT32_MAX);
		return (uint32_t)dag.clusters.size() - 1;
	};

	for (uint32_t i = 0; i < p_leaves; i++) {
		current.push_back(add_cluster(0, 0, 0.0f));
	}
	uint32_t level = 0;
	while (current.size() > 2) {
		LocalVector<uint32_t> made;
		for (uint32_t first = 0; first < current.size(); first += 4) {
			const uint32_t group = next_group++;
			const float error = 0.1f * (float)(level + 1) + 0.001f * (float)group;
			for (uint32_t k = first; k < MIN(first + 4, current.size()); k++) {
				Cluster &child = dag.clusters[current[k]].cluster;
				child.parent_center[0] = (float)group;
				child.parent_center[1] = 100.0f;
				child.parent_radius = 2.0f + (float)(level + 1);
				child.parent_error = error;
				dag.group_of_input[current[k]] = group;
			}
			for (int m = 0; m < 2; m++) {
				made.push_back(add_cluster(level + 1, group, error));
			}
		}
		current = made;
		level++;
	}
	dag.level_count = level + 1;
	return dag;
}

static PackInfo info_for(const Dag &p_dag) {
	PackInfo info;
	info.level_count = p_dag.level_count;
	info.leaf_cluster_count = 0;
	for (const PackCluster &pc : p_dag.clusters) {
		if (pc.cluster.get_level() == 0) {
			info.leaf_cluster_count++;
		}
	}
	info.source_vertex_count = 20 * p_dag.clusters.size();
	info.source_triangle_count = 30 * info.leaf_cluster_count;
	return info;
}

TEST_CASE("[VirtualGeometry] A packed blob gives every cluster's triangles back") {
	Dag dag = make_dag(64);
	const Dag source_dag = make_dag(64); // The same again: pack() reorders its input.
	const LocalVector<PackCluster> &original = source_dag.clusters;
	Vector<uint8_t> blob = pack(dag.clusters, info_for(dag));
	REQUIRE(!blob.is_empty());

	View view;
	REQUIRE(parse(blob, view));
	CHECK(view.header.cluster_count == original.size());
	CHECK(view.header.page_count > 0);

	// Clusters are found again by their unique centre.
	LocalVector<uint32_t> indices;
	for (uint32_t i = 0; i < view.header.cluster_count; i++) {
		const Cluster &c = view.clusters[i];
		const uint32_t source = (uint32_t)c.bounds_center[0];
		REQUIRE(source < original.size());
		unpack_indices(view, i, indices);
		REQUIRE(indices.size() == original[source].indices.size());
		for (uint32_t k = 0; k < indices.size(); k++) {
			CHECK(indices[k] == original[source].indices[k]);
		}
		CHECK(c.get_triangle_count() == 30);
		CHECK(c.get_vertex_count() <= 20);
		CHECK(c.get_level() == original[source].cluster.get_level());
	}
}

TEST_CASE("[VirtualGeometry] Pages hold whole sibling sets and are ordered so a missing page has a resident stand-in") {
	Dag dag = make_dag(256);
	const Dag source_dag = make_dag(256);
	const LocalVector<uint32_t> &group_of_input = source_dag.group_of_input;
	Vector<uint8_t> blob = pack(dag.clusters, info_for(dag));
	REQUIRE(!blob.is_empty());
	View view;
	REQUIRE(parse(blob, view));
	REQUIRE(view.header.page_count > 1);

	for (uint32_t p = 0; p < view.header.page_count; p++) {
		const PageInfo &page = view.pages[p];
		CHECK(page.size_words <= PAGE_WORDS);
		// Coarsest first.
		if (p > 0) {
			CHECK(view.pages[p - 1].max_level >= page.max_level);
		}
		for (uint32_t d = 0; d < page.dep_count; d++) {
			CHECK(view.deps[page.dep_first + d] < p);
		}
	}

	// Siblings (the clusters one group consumed) share a page; the clusters a group made know the page of their children, and
	// that page lists the page they are in (unless it is the same one).
	HashMap<uint32_t, uint32_t> page_of_group;
	for (uint32_t i = 0; i < view.header.cluster_count; i++) {
		const uint32_t source = (uint32_t)view.clusters[i].bounds_center[0];
		const uint32_t group = group_of_input[source];
		if (group != UINT32_MAX) {
			if (page_of_group.has(group)) {
				CHECK(page_of_group[group] == view.clusters[i].page);
			} else {
				page_of_group.insert(group, view.clusters[i].page);
			}
		}
	}
	for (uint32_t i = 0; i < view.header.cluster_count; i++) {
		const Cluster &c = view.clusters[i];
		if (c.get_level() == 0) {
			CHECK(c.child_page == NO_PAGE);
			continue;
		}
		const uint32_t made_by = (uint32_t)c.lod_center[0];
		REQUIRE(page_of_group.has(made_by));
		CHECK(c.child_page == page_of_group[made_by]);
		if (c.child_page != c.page) {
			const PageInfo &children = view.pages[c.child_page];
			bool listed = false;
			for (uint32_t d = 0; d < children.dep_count; d++) {
				listed = listed || view.deps[children.dep_first + d] == c.page;
			}
			CHECK(listed);
		}
	}

	// A cluster nothing replaces lives in a pinned page.
	for (uint32_t i = 0; i < view.header.cluster_count; i++) {
		if (view.clusters[i].parent_error >= FLT_MAX) {
			CHECK(view.pages[view.clusters[i].page].is_pinned());
		}
	}
}

TEST_CASE("[VirtualGeometry] A blob of the first format is rewritten in the current one") {
	const Dag dag = make_dag(32);
	const LocalVector<PackCluster> &original = dag.clusters;

	// Version 1: eight words of header, 64 byte clusters, 32-bit indices of every cluster.
	Vector<uint8_t> old;
	{
		struct HeaderV1 {
			uint32_t magic, version, cluster_count, index_count, leaf_cluster_count, level_count, source_triangle_count, source_vertex_count;
		};
		struct ClusterV1 {
			float bounds_center[3], bounds_radius, lod_center[3], lod_radius, parent_center[3], parent_radius, self_error, parent_error;
			uint32_t first_index, triangle_count_and_level;
		};
		const PackInfo info = info_for(dag);
		LocalVector<ClusterV1> v1;
		LocalVector<uint32_t> all;
		for (const PackCluster &pc : original) {
			ClusterV1 c = {};
			memcpy(c.bounds_center, pc.cluster.bounds_center, sizeof(float) * 4);
			memcpy(c.lod_center, pc.cluster.lod_center, sizeof(float) * 4);
			memcpy(c.parent_center, pc.cluster.parent_center, sizeof(float) * 4);
			c.self_error = pc.cluster.self_error;
			c.parent_error = pc.cluster.parent_error;
			c.first_index = all.size();
			c.triangle_count_and_level = (uint32_t)(pc.indices.size() / 3) | (pc.cluster.get_level() << 16);
			for (uint32_t v : pc.indices) {
				all.push_back(v);
			}
			v1.push_back(c);
		}
		HeaderV1 h = { MAGIC, 1, original.size(), all.size(), info.leaf_cluster_count, info.level_count, info.source_triangle_count, info.source_vertex_count };
		old.resize(sizeof(HeaderV1) + v1.size() * sizeof(ClusterV1) + all.size() * sizeof(uint32_t));
		uint8_t *w = old.ptrw();
		memcpy(w, &h, sizeof(h));
		w += sizeof(h);
		memcpy(w, v1.ptr(), v1.size() * sizeof(ClusterV1));
		w += v1.size() * sizeof(ClusterV1);
		memcpy(w, all.ptr(), all.size() * sizeof(uint32_t));
	}

	View view;
	CHECK(!parse(old, view));
	REQUIRE(is_upgradable(old));
	Vector<uint8_t> converted = upgrade(old);
	REQUIRE(!converted.is_empty());
	REQUIRE(parse(converted, view));
	CHECK(view.header.version == VERSION);
	CHECK(view.header.cluster_count == original.size());

	LocalVector<uint32_t> indices;
	for (uint32_t i = 0; i < view.header.cluster_count; i++) {
		const uint32_t source = (uint32_t)view.clusters[i].bounds_center[0];
		unpack_indices(view, i, indices);
		REQUIRE(indices.size() == original[source].indices.size());
		for (uint32_t k = 0; k < indices.size(); k++) {
			CHECK(indices[k] == original[source].indices[k]);
		}
	}

	// Garbage is not upgradable, and a truncated blob is refused.
	Vector<uint8_t> truncated = old;
	truncated.resize(old.size() - 8);
	CHECK(upgrade(truncated).is_empty());
}

TEST_CASE("[VirtualGeometry] Each page lists the vertices its clusters use, within the vertex pool's slot") {
	// 256 leaves of 20 vertices each: the leaf level needs more vertices than a page may list, so the limit is what cuts it.
	Dag dag = make_dag(256);
	const Dag source_dag = make_dag(256);
	const LocalVector<PackCluster> &original = source_dag.clusters;
	Vector<uint8_t> blob = pack(dag.clusters, info_for(dag));
	REQUIRE(!blob.is_empty());
	View view;
	REQUIRE(parse(blob, view));

	uint32_t listed_total = 0;
	uint32_t fullest = 0;
	for (uint32_t p = 0; p < view.header.page_count; p++) {
		const PageInfo &page = view.pages[p];
		CHECK(page.vertex_count <= PAGE_VERTICES);
		CHECK(page.vertex_count <= page.size_words);
		fullest = MAX(fullest, page.vertex_count);
		listed_total += page.vertex_count;
		// No vertex twice in a list.
		HashSet<uint32_t> seen;
		const uint32_t *list = view.payload + page.offset_words;
		for (uint32_t k = 0; k < page.vertex_count; k++) {
			CHECK(!seen.has(list[k]));
			seen.insert(list[k]);
			CHECK(list[k] < view.header.source_vertex_count);
		}
	}
	CHECK(view.header.page_vertex_count == listed_total);
	CHECK(fullest > PAGE_VERTICES / 2); // The test is about the limit: some page comes near it.

	// What the cull does with the vertex pool: a corner's position in its page's list, plus the slot's first vertex, finds
	// the vertex the page copied there. Here the slot is the page's number and the pool is the pages' lists one after the other.
	for (uint32_t i = 0; i < view.header.cluster_count; i++) {
		const Cluster &c = view.clusters[i];
		const PageInfo &page = view.pages[c.page];
		const uint32_t *base = view.payload + page.offset_words;
		const uint32_t *table = base + c.data_offset;
		CHECK(c.data_offset >= page.vertex_count);
		CHECK(c.data_offset + (c.get_vertex_count() + 1) / 2 + (c.get_triangle_count() * 3 + 3) / 4 <= page.size_words);
		const uint8_t *triangles = reinterpret_cast<const uint8_t *>(table + (c.get_vertex_count() + 1) / 2);
		const uint32_t source = (uint32_t)c.bounds_center[0];
		REQUIRE(source < original.size());
		for (uint32_t k = 0; k < c.get_triangle_count() * 3; k++) {
			const uint32_t local = triangles[k];
			REQUIRE(local < c.get_vertex_count());
			const uint32_t position = (table[local >> 1] >> ((local & 1) * 16)) & 0xffff;
			REQUIRE(position < page.vertex_count);
			const uint32_t pooled = c.page * PAGE_VERTICES + position;
			const uint32_t vertex = view.payload[view.pages[pooled / PAGE_VERTICES].offset_words + pooled % PAGE_VERTICES];
			CHECK(vertex == original[source].indices[k]);
		}
	}
}

// Writes a version 4 blob of a parsed current one: no vertex lists, 32 byte pages, 32-bit global indices in each table.
static Vector<uint8_t> downgrade_to_v4(const View &p_view) {
	struct PageInfoV4 {
		uint32_t offset_words, size_words, dep_first, dep_count, min_level, max_level, flags, cluster_count;
	};
	LocalVector<Cluster> clusters;
	LocalVector<PageInfoV4> pages;
	LocalVector<uint32_t> payload;
	for (uint32_t i = 0; i < p_view.header.cluster_count; i++) {
		clusters.push_back(p_view.clusters[i]);
	}
	for (uint32_t p = 0; p < p_view.header.page_count; p++) {
		const PageInfo &page = p_view.pages[p];
		PageInfoV4 old = { (uint32_t)payload.size(), 0, page.dep_first, page.dep_count, page.min_level, page.max_level, page.flags, page.cluster_count };
		const uint32_t *base = p_view.payload + page.offset_words;
		for (uint32_t i = 0; i < clusters.size(); i++) {
			Cluster &c = clusters[i];
			if (c.page != p) {
				continue;
			}
			const uint32_t *table = base + c.data_offset;
			const uint32_t vertices = c.get_vertex_count();
			c.data_offset = payload.size() - old.offset_words;
			for (uint32_t k = 0; k < vertices; k++) {
				payload.push_back(base[(table[k >> 1] >> ((k & 1) * 16)) & 0xffff]);
			}
			const uint32_t triangle_words = (c.get_triangle_count() * 3 + 3) / 4;
			for (uint32_t k = 0; k < triangle_words; k++) {
				payload.push_back(table[(vertices + 1) / 2 + k]);
			}
		}
		old.size_words = payload.size() - old.offset_words;
		pages.push_back(old);
	}
	Header h = p_view.header;
	h.version = 4;
	h.payload_words = payload.size();
	h.page_vertex_count = 0;
	Vector<uint8_t> out;
	out.resize(sizeof(Header) + clusters.size() * sizeof(Cluster) + h.task_count * sizeof(Task) + pages.size() * sizeof(PageInfoV4) + h.dep_count * sizeof(uint32_t) + payload.size() * sizeof(uint32_t));
	uint8_t *w = out.ptrw();
	memcpy(w, &h, sizeof(Header));
	w += sizeof(Header);
	memcpy(w, clusters.ptr(), clusters.size() * sizeof(Cluster));
	w += clusters.size() * sizeof(Cluster);
	memcpy(w, p_view.tasks, h.task_count * sizeof(Task));
	w += h.task_count * sizeof(Task);
	memcpy(w, pages.ptr(), pages.size() * sizeof(PageInfoV4));
	w += pages.size() * sizeof(PageInfoV4);
	memcpy(w, p_view.deps, h.dep_count * sizeof(uint32_t));
	w += h.dep_count * sizeof(uint32_t);
	memcpy(w, payload.ptr(), payload.size() * sizeof(uint32_t));
	return out;
}

TEST_CASE("[VirtualGeometry] A blob of format 4 (pages without vertex lists) is rewritten in the current one") {
	Dag dag = make_dag(128);
	const Dag source_dag = make_dag(128);
	const LocalVector<PackCluster> &original = source_dag.clusters;
	Vector<uint8_t> blob = pack(dag.clusters, info_for(dag));
	REQUIRE(!blob.is_empty());
	View current;
	REQUIRE(parse(blob, current));
	const Vector<uint8_t> old = downgrade_to_v4(current);

	View view;
	CHECK(!parse(old, view));
	REQUIRE(is_upgradable(old));
	Vector<uint8_t> converted = upgrade(old);
	REQUIRE(!converted.is_empty());
	REQUIRE(parse(converted, view));
	CHECK(view.header.version == VERSION);
	CHECK(view.header.cluster_count == original.size());
	CHECK(view.header.page_vertex_count > 0);
	CHECK(view.header.source_vertex_count == current.header.source_vertex_count);
	CHECK(view.header.level_count == current.header.level_count);

	LocalVector<uint32_t> indices;
	for (uint32_t i = 0; i < view.header.cluster_count; i++) {
		const Cluster &c = view.clusters[i];
		const uint32_t source = (uint32_t)c.bounds_center[0];
		REQUIRE(source < original.size());
		CHECK(c.self_error == original[source].cluster.self_error);
		CHECK(c.parent_error == original[source].cluster.parent_error);
		CHECK(c.get_level() == original[source].cluster.get_level());
		unpack_indices(view, i, indices);
		REQUIRE(indices.size() == original[source].indices.size());
		for (uint32_t k = 0; k < indices.size(); k++) {
			CHECK(indices[k] == original[source].indices[k]);
		}
	}

	// A truncated one is refused, and so is a version this build never wrote.
	Vector<uint8_t> truncated = old;
	truncated.resize(old.size() - 4);
	CHECK(upgrade(truncated).is_empty());
	Vector<uint8_t> other = old;
	other.ptrw()[4] = 3;
	CHECK(!is_upgradable(other));
}

} // namespace TestVirtualGeometryData
