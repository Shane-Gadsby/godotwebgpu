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

#include "core/io/dir_access.h"
#include "core/templates/hash_set.h"
#include "servers/rendering/virtual_geometry_data.h"
#include "servers/rendering/virtual_geometry_ranges.h"
#include "tests/test_utils.h"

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
	HeaderV5 h;
	memcpy((void *)&h, &p_view.header, sizeof(HeaderV5));
	h.version = 4;
	h.payload_words = payload.size();
	h.page_vertex_count = 0;
	Vector<uint8_t> out;
	out.resize(sizeof(HeaderV5) + clusters.size() * sizeof(Cluster) + h.task_count * sizeof(Task) + pages.size() * sizeof(PageInfoV4) + h.dep_count * sizeof(uint32_t) + payload.size() * sizeof(uint32_t));
	uint8_t *w = out.ptrw();
	memcpy(w, &h, sizeof(HeaderV5));
	w += sizeof(HeaderV5);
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

TEST_CASE("[VirtualGeometry] A blob of format 5 (the 48 byte header) is rewritten in the current one") {
	Dag dag = make_dag(64);
	Vector<uint8_t> blob = pack(dag.clusters, info_for(dag));
	REQUIRE(!blob.is_empty());
	View current;
	REQUIRE(parse(blob, current));
	HeaderV5 h;
	memcpy((void *)&h, &current.header, sizeof(HeaderV5));
	h.version = 5;
	Vector<uint8_t> old;
	old.resize(blob.size() - sizeof(Header) + sizeof(HeaderV5));
	memcpy(old.ptrw(), &h, sizeof(HeaderV5));
	memcpy(old.ptrw() + sizeof(HeaderV5), blob.ptr() + sizeof(Header), blob.size() - sizeof(Header));

	View view;
	CHECK(!parse(old, view));
	REQUIRE(is_upgradable(old));
	const Vector<uint8_t> converted = upgrade(old);
	REQUIRE(converted.size() == blob.size());
	CHECK(memcmp(converted.ptr(), blob.ptr(), blob.size()) == 0);
	Vector<uint8_t> truncated = old;
	truncated.resize(old.size() - 4);
	CHECK(upgrade(truncated).is_empty());
}

static uint64_t vhash(const Vector<uint8_t> &p_vertex_data, const Vector<uint8_t> &p_attribute_data) {
	return vertex_data_hash(p_vertex_data.ptr(), p_vertex_data.size(), p_attribute_data.ptr(), p_attribute_data.size());
}

// A surface for a blob: per vertex a 12 byte position, an 8 byte normal and tangent and an 8 byte attribute, each filled with
// bytes of its index and block, so a gathered vertex shows where it came from.
static PageFileSurface surface_for(const Vector<uint8_t> &p_blob, uint32_t p_vertex_count) {
	PageFileSurface s;
	s.blob = p_blob;
	s.format = 0x1234;
	s.vertex_count = p_vertex_count;
	s.position_stride = 12;
	s.normal_stride = 8;
	s.attribute_stride = 8;
	s.vertex_data.resize(p_vertex_count * 20);
	s.attribute_data.resize(p_vertex_count * 8);
	for (uint32_t v = 0; v < p_vertex_count; v++) {
		for (uint32_t b = 0; b < 12; b++) {
			s.vertex_data.write[v * 12 + b] = uint8_t(v * 7 + b);
		}
		for (uint32_t b = 0; b < 8; b++) {
			s.vertex_data.write[p_vertex_count * 12 + v * 8 + b] = uint8_t(v * 11 + b + 1);
			s.attribute_data.write[v * 8 + b] = uint8_t(v * 13 + b + 2);
		}
	}
	s.index_data.resize(30);
	for (int i = 0; i < 30; i++) {
		s.index_data.write[i] = uint8_t(i + 3);
	}
	s.index_count = 15;
	PageFileSurface::LOD lod;
	lod.edge_length = 0.5f;
	lod.index_data.resize(6);
	lod.index_data.fill(9);
	s.lods.push_back(lod);
	return s;
}

TEST_CASE("[VirtualGeometry] A page file holds each page's payload and gathered vertices, and the surface's arrays") {
	Dag dag = make_dag(256);
	const Vector<uint8_t> blob = pack(dag.clusters, info_for(dag));
	View view;
	REQUIRE(parse(blob, view));
	REQUIRE(view.header.page_count > 1);
	const PageFileSurface s = surface_for(blob, view.header.source_vertex_count);
	const String path = TestUtils::get_temp_path("vg_page_file.vgpages");

	Vector<uint8_t> named;
	{
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_32(0); // A section need not start the file.
		named = write_page_file_section(f, path, s);
	}
	REQUIRE(!named.is_empty());
	View nview;
	REQUIRE(parse(named, nview));
	REQUIRE(nview.source != nullptr);
	CHECK(nview.has_payload());
	CHECK(nview.source->section_offset == 4);
	CHECK(nview.source->hash == blob_hash(blob));
	CHECK(blob_hash(named) == blob_hash(blob));
	CHECK(without_source(named) == blob);

	// The renderer's copy without the payload, and back.
	const Vector<uint8_t> stripped = without_payload(named);
	View sview;
	REQUIRE(parse(stripped, sview));
	CHECK(!sview.has_payload());
	CHECK(sview.get_source_path() == path);
	CHECK(stripped.size() == named.size() - (int64_t)view.header.payload_words * 4);

	PageFile file;
	REQUIRE(file.open(sview, s.format, vhash(s.vertex_data, s.attribute_data)));
	LocalVector<uint32_t> payload;
	REQUIRE(file.read_payload(sview, payload));
	CHECK(with_payload(stripped, payload.ptr()) == named);

	// Every record: the payload words, then the vertices of the page's list, block by block.
	Ref<FileAccess> rf = file.open_for_read();
	REQUIRE(rf.is_valid());
	const uint8_t *positions = s.vertex_data.ptr();
	const uint8_t *normals = positions + s.vertex_count * 12;
	for (uint32_t p = 0; p < view.header.page_count; p++) {
		const PageInfo &page = view.pages[p];
		LocalVector<uint8_t> record;
		record.resize(file.get_record_size(p));
		REQUIRE(record.size() == page.size_words * 4 + page.vertex_count * 28);
		REQUIRE(file.read_record(rf, p, record.size(), record.ptr()));
		CHECK(memcmp(record.ptr(), view.payload + page.offset_words, page.size_words * 4) == 0);
		const uint8_t *at = record.ptr() + page.size_words * 4;
		bool same = true;
		for (uint32_t k = 0; k < page.vertex_count; k++) {
			const uint32_t v = view.payload[page.offset_words + k];
			same = same && memcmp(at + k * 12, positions + v * 12, 12) == 0;
			same = same && memcmp(at + page.vertex_count * 12 + k * 8, normals + v * 8, 8) == 0;
			same = same && memcmp(at + page.vertex_count * 20 + k * 8, s.attribute_data.ptr() + v * 8, 8) == 0;
		}
		CHECK(same);
	}

	PageFileArrays arrays;
	REQUIRE(file.read_arrays(arrays));
	CHECK(arrays.vertex_data == s.vertex_data);
	CHECK(arrays.attribute_data == s.attribute_data);
	CHECK(arrays.index_data == s.index_data);
	REQUIRE(arrays.lods.size() == 1);
	CHECK(arrays.lods[0].edge_length == 0.5f);
	CHECK(arrays.lods[0].index_data == s.lods[0].index_data);

	// Written for another format or other vertices, or a blob that changed since: not opened.
	PageFile other;
	CHECK(!other.open(sview, s.format + 1, vhash(s.vertex_data, s.attribute_data)));
	Vector<uint8_t> vertices = s.vertex_data;
	vertices.write[0] ^= 1;
	CHECK(!other.open(sview, s.format, vhash(vertices, s.attribute_data)));
	CHECK(!other.open(sview, s.format, vhash(s.vertex_data, s.attribute_data) ^ 1));
	CHECK(!other.open(view, s.format, vhash(s.vertex_data, s.attribute_data))); // Names no file.

	// A file rewritten after it was opened (a reimport) fails its reads rather than handing out other data.
	{
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ_WRITE);
		REQUIRE(f.is_valid());
		f->seek(4 + 8); // The section header's hash.
		f->store_64(0x1234567);
	}
	CHECK(file.open_for_read().is_null());
	CHECK(!file.read_arrays(arrays));
	CHECK(!file.read_payload(sview, payload));

	// A missing file is not opened.
	DirAccess::remove_absolute(path);
	PageFile missing;
	CHECK(!missing.open(sview, s.format, vhash(s.vertex_data, s.attribute_data)));
}

TEST_CASE("[VirtualGeometry] A page file is not written for arrays that do not fit the data") {
	Dag dag = make_dag(32);
	const Vector<uint8_t> blob = pack(dag.clusters, info_for(dag));
	View view;
	REQUIRE(parse(blob, view));
	PageFileSurface s = surface_for(blob, view.header.source_vertex_count);
	s.vertex_count -= 1; // Another vertex count than the data was built for.
	const String path = TestUtils::get_temp_path("vg_page_file_bad.vgpages");
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	ERR_PRINT_OFF;
	CHECK(write_page_file_section(f, path, s).is_empty());
	s = surface_for(blob, view.header.source_vertex_count);
	s.attribute_data.resize(4);
	CHECK(write_page_file_section(f, path, s).is_empty());
	ERR_PRINT_ON;
	f.unref();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[VirtualGeometry] A surface saved without its arrays opens from the page file's own sizes") {
	Dag dag = make_dag(256);
	const Vector<uint8_t> blob = pack(dag.clusters, info_for(dag));
	View view;
	REQUIRE(parse(blob, view));
	const PageFileSurface s = surface_for(blob, view.header.source_vertex_count);
	const String path = TestUtils::get_temp_path("vg_page_file_external.vgpages");
	Vector<uint8_t> named;
	{
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		named = write_page_file_section(f, path, s);
	}
	REQUIRE(!named.is_empty());
	const Vector<uint8_t> stripped = without_payload(named);
	REQUIRE(!stripped.is_empty());
	CHECK(is_external(stripped));
	CHECK(!is_external(named));
	CHECK(!is_external(blob));
	CHECK(!is_external(Vector<uint8_t>()));

	View sview;
	REQUIRE(parse(stripped, sview));
	// Without the vertex data to hash, the section's own hash stands in; with it, a wrong one is refused as before.
	PageFile file;
	CHECK(file.open(sview, s.format, 0, false));
	CHECK(file.vertex_bytes == s.vertex_data.size());
	CHECK(file.attribute_bytes == s.attribute_data.size());
	CHECK(file.index_bytes == s.index_data.size());
	REQUIRE(file.lod_sizes.size() == 1);
	CHECK(file.lod_sizes[0].edge_length == 0.5f);
	CHECK(file.lod_sizes[0].bytes == s.lods[0].index_data.size());
	CHECK(file.arrays_match(s.vertex_count, s.index_count));
	CHECK(!file.arrays_match(s.vertex_count - 1, s.index_count));
	CHECK(!file.arrays_match(s.vertex_count, s.index_count + 3));
	PageFile hashed;
	CHECK(!hashed.open(sview, s.format, 12345, true));
	CHECK(hashed.open(sview, s.format, vhash(s.vertex_data, s.attribute_data), true));
	PageFile wrong_format;
	CHECK(!wrong_format.open(sview, s.format + 1, 0, false));

	// What a loader checks, and what it reads back: the blob whole again, and the arrays.
	CHECK(check_external(stripped, s.format, s.vertex_count, s.index_count));
	CHECK(!check_external(stripped, s.format + 1, s.vertex_count, s.index_count));
	CHECK(!check_external(stripped, s.format, s.vertex_count - 1, s.index_count));
	CHECK(!check_external(stripped, s.format, s.vertex_count, s.index_count + 3));
	CHECK(!check_external(named, s.format, s.vertex_count, s.index_count)); // Whole: nothing to take from the file.
	Vector<uint8_t> whole;
	PageFileArrays arrays;
	REQUIRE(read_external(stripped, s.format, s.vertex_count, s.index_count, whole, arrays));
	CHECK(whole == named);
	CHECK(arrays.vertex_data == s.vertex_data);
	CHECK(arrays.attribute_data == s.attribute_data);
	CHECK(arrays.index_data == s.index_data);
	REQUIRE(arrays.lods.size() == 1);
	CHECK(arrays.lods[0].index_data == s.lods[0].index_data);

	// A file that is gone, or shorter than its section, is no surface.
	DirAccess::remove_absolute(path);
	CHECK(!check_external(stripped, s.format, s.vertex_count, s.index_count));
	CHECK(!read_external(stripped, s.format, s.vertex_count, s.index_count, whole, arrays));
}

TEST_CASE("[VirtualGeometry] The leaf clusters make the index data again") {
	Dag dag = make_dag(64);
	const Vector<uint8_t> blob = pack(dag.clusters, info_for(dag));
	View view;
	REQUIRE(parse(blob, view));
	const uint32_t leaves = view.header.leaf_cluster_count;
	const uint32_t index_count = leaves * 90; // Thirty triangles each.
	const uint32_t vertex_count = view.header.source_vertex_count;

	for (const uint32_t vertices : { vertex_count, 70000u }) {
		CHECK(can_rebuild_index_data(view, index_count, vertices));
		Vector<uint8_t> out;
		REQUIRE(rebuild_index_data(view, index_count, vertices, out));
		const bool is_16 = vertices <= 65536;
		REQUIRE((uint64_t)out.size() == (uint64_t)index_count * (is_16 ? 2 : 4));
		// Every leaf's triangles, in the clusters' order, exactly as unpack_indices() reads them.
		uint64_t at = 0;
		bool same = true;
		LocalVector<uint32_t> indices;
		for (uint32_t c = 0; c < leaves; c++) {
			unpack_indices(view, c, indices);
			for (uint32_t index : indices) {
				uint32_t got = 0;
				if (is_16) {
					uint16_t v = 0;
					memcpy(&v, out.ptr() + at * 2, 2);
					got = v;
				} else {
					memcpy(&got, out.ptr() + at * 4, 4);
				}
				same = same && got == index;
				at++;
			}
		}
		CHECK(same);
		CHECK(at == index_count);
	}

	// Anything that is not this mesh's triangles is refused, and nothing is written.
	Vector<uint8_t> out;
	CHECK(!can_rebuild_index_data(view, index_count + 3, vertex_count));
	CHECK(!can_rebuild_index_data(view, index_count - 3, vertex_count));
	CHECK(!can_rebuild_index_data(view, index_count, 0));
	CHECK(!rebuild_index_data(view, index_count + 3, vertex_count, out));
	CHECK(!rebuild_index_data(view, index_count, 20, out)); // The indices reach past 20 vertices.
	CHECK(out.is_empty());
	const Vector<uint8_t> external = [&]() {
		const String path = TestUtils::get_temp_path("vg_page_file_rebuild.vgpages");
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		const Vector<uint8_t> named = write_page_file_section(f, path, surface_for(blob, vertex_count));
		f.unref();
		DirAccess::remove_absolute(path);
		return without_payload(named);
	}();
	View eview;
	REQUIRE(parse(external, eview));
	CHECK(!can_rebuild_index_data(eview, index_count, vertex_count)); // No payload to read them from.
}

TEST_CASE("[VirtualGeometry] The vertex pool's range allocator hands out runs, joins freed neighbours and refuses a double free") {
	VirtualGeometryRanges ranges;
	ranges.reset(100);
	CHECK(ranges.get_free_total() == 100);
	CHECK(ranges.get_free_range_count() == 1);

	const uint32_t a = ranges.allocate(30);
	const uint32_t b = ranges.allocate(20);
	const uint32_t c = ranges.allocate(10);
	const uint32_t d = ranges.allocate(25);
	CHECK(a == 0);
	CHECK(b == 30);
	CHECK(c == 50);
	CHECK(d == 60);
	CHECK(ranges.get_free_total() == 15);
	CHECK(ranges.allocate(16) == VirtualGeometryRanges::NONE); // Not even a free range that long.
	CHECK(ranges.get_free_total() == 15); // A failed allocation takes nothing.

	// Freeing the middle of three neighbours leaves a hole, and freeing its neighbours joins all three into one.
	CHECK(ranges.release(b, 20));
	CHECK(ranges.get_free_range_count() == 2);
	CHECK(ranges.get_largest_free() == 20);
	CHECK(ranges.get_run_if_released(a, 30) == 50); // Would join the hole behind it.
	CHECK(ranges.get_run_if_released(c, 10) == 30); // Would join the hole in front of it.
	CHECK(ranges.release(a, 30));
	CHECK(ranges.get_free_range_count() == 2);
	CHECK(ranges.get_largest_free() == 50);
	CHECK(ranges.release(c, 10));
	CHECK(ranges.get_free_range_count() == 2); // The hole 0 to 60 and the tail from 85.
	CHECK(ranges.get_largest_free() == 60);
	CHECK(ranges.release(d, 25));
	CHECK(ranges.get_free_range_count() == 1); // Everything is one range again.
	CHECK(ranges.get_largest_free() == 100);
	CHECK(ranges.get_free_total() == 100);
	CHECK(ranges.is_consistent());

	// A double free, a free over a free range and a free past the end change nothing.
	const uint32_t e = ranges.allocate(40);
	CHECK(ranges.release(e, 40));
	CHECK(!ranges.release(e, 40));
	CHECK(!ranges.release(10, 5));
	CHECK(!ranges.release(95, 10));
	CHECK(ranges.get_free_total() == 100);
	CHECK(ranges.is_consistent());

	// Best fit: the smallest free range that holds the run, so the big one is kept for the big run.
	ranges.reset(100);
	const uint32_t p0 = ranges.allocate(50);
	const uint32_t p1 = ranges.allocate(10); // Offset 50.
	const uint32_t p2 = ranges.allocate(10); // Offset 60.
	const uint32_t p3 = ranges.allocate(30); // Offset 70: the pool is full.
	CHECK(p0 == 0);
	CHECK(p1 == 50);
	CHECK(p2 == 60);
	CHECK(p3 == 70);
	CHECK(ranges.get_free_total() == 0);
	ranges.release(p0, 50); // A hole of 50 at 0.
	ranges.release(p2, 10); // A hole of 10 at 60.
	CHECK(ranges.allocate(8) == 60); // The 10 holds it more tightly than the 50, which first fit would have cut.
	CHECK(ranges.allocate(8) == 0); // The 2 left at 68 are too small, so the big one it is.
	CHECK(ranges.allocate(42) == 8);
	CHECK(ranges.get_free_total() == 2);
	CHECK(ranges.is_consistent());

	// Fragmentation: the free total is enough but no run is.
	ranges.reset(64);
	Vector<uint32_t> offsets;
	for (int i = 0; i < 8; i++) {
		offsets.push_back(ranges.allocate(8));
	}
	CHECK(ranges.get_free_total() == 0);
	for (int i = 0; i < 8; i += 2) {
		CHECK(ranges.release(offsets[i], 8)); // Every other run: four holes of 8.
	}
	CHECK(ranges.get_free_total() == 32);
	CHECK(ranges.get_largest_free() == 8);
	CHECK(ranges.allocate(16) == VirtualGeometryRanges::NONE);
	CHECK(ranges.get_run_if_released(offsets[1], 8) == 24); // Freeing one run between two holes makes 24.
	CHECK(ranges.release(offsets[1], 8));
	CHECK(ranges.allocate(24) == 0);

	// Growing adds free vertices at the end and joins the free tail.
	ranges.reset(10);
	CHECK(ranges.allocate(4) == 0);
	ranges.grow(30);
	CHECK(ranges.get_capacity() == 30);
	CHECK(ranges.get_free_range_count() == 1);
	CHECK(ranges.get_largest_free() == 26);
	CHECK(ranges.allocate(10) == 4);
	CHECK(ranges.is_consistent());
	ranges.reset(10);
	CHECK(ranges.allocate(10) == 0);
	ranges.grow(15);
	CHECK(ranges.get_free_range_count() == 1);
	CHECK(ranges.allocate(5) == 10);
	CHECK(ranges.is_consistent());
}

TEST_CASE("[VirtualGeometry] The vertex pool's range allocator never overlaps two live runs under a random load") {
	// A page's worth of runs (100 to 2048 vertices) allocated and freed in a random order against a plain bitmap.
	constexpr uint32_t CAPACITY = 20000;
	VirtualGeometryRanges ranges;
	ranges.reset(CAPACITY);
	LocalVector<uint8_t> owner;
	owner.resize_initialized(CAPACITY);
	struct Live {
		uint32_t offset;
		uint32_t size;
		uint8_t tag;
	};
	LocalVector<Live> live;
	uint64_t state = 12345;
	auto next = [&state]() {
		state = state * 6364136223846793005ULL + 1442695040888963407ULL;
		return (uint32_t)(state >> 33);
	};
	uint32_t failures = 0;
	bool ok = true;
	for (int step = 0; step < 20000; step++) {
		if (live.size() < 12 || next() % 100 < 50) {
			const uint32_t size = 100 + next() % 1949;
			const uint32_t offset = ranges.allocate(size);
			if (offset == VirtualGeometryRanges::NONE) {
				failures++;
			} else {
				ok = ok && offset + size <= CAPACITY;
				const uint8_t tag = 1 + (step % 250);
				for (uint32_t i = 0; i < size && ok; i++) {
					ok = ok && owner[offset + i] == 0; // Nothing else owns it.
					owner[offset + i] = tag;
				}
				live.push_back({ offset, size, tag });
			}
		} else {
			const uint32_t pick = next() % live.size();
			const Live l = live[pick];
			live.remove_at_unordered(pick);
			for (uint32_t i = 0; i < l.size; i++) {
				ok = ok && owner[l.offset + i] == l.tag;
				owner[l.offset + i] = 0;
			}
			ok = ok && ranges.release(l.offset, l.size);
		}
		if (step % 500 == 0) {
			ok = ok && ranges.is_consistent();
		}
		if (!ok) {
			break;
		}
	}
	CHECK(ok);
	CHECK(ranges.is_consistent());
	uint32_t used = 0;
	for (const Live &l : live) {
		used += l.size;
	}
	CHECK(ranges.get_used() == used);
	// The pool was crowded enough for some allocations to fail, so the test did walk the full, fragmented cases.
	CHECK(failures > 0);
	for (const Live &l : live) {
		CHECK(ranges.release(l.offset, l.size));
	}
	CHECK(ranges.get_free_range_count() == 1);
	CHECK(ranges.get_largest_free() == CAPACITY);
}

} // namespace TestVirtualGeometryData
