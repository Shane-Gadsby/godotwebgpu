/**************************************************************************/
/*  virtual_geometry_builder.cpp                                          */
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

#include "virtual_geometry_builder.h"

#include "core/math/math_funcs.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/virtual_geometry_data.h"

#include <thirdparty/meshoptimizer/meshoptimizer.h>

#include <float.h>

namespace {

struct BuildCluster {
	LocalVector<uint32_t> indices;
	float bounds[4] = {};
	float lod[4] = {};
	float parent[4] = {};
	float self_error = 0.0f;
	float parent_error = FLT_MAX;
	uint32_t level = 0;
};

// Cuts a triangle list into clusters. Every cluster gets the group's LOD sphere and error as its own.
void cut_clusters(const LocalVector<uint32_t> &p_indices, const float *p_positions, size_t p_vertex_count, uint32_t p_level, const float p_lod_sphere[4], float p_lod_error, bool p_leaf, LocalVector<BuildCluster> &r_out) {
	if (p_indices.is_empty()) {
		return;
	}
	const size_t max_meshlets = meshopt_buildMeshletsBound(p_indices.size(), VirtualGeometry::CLUSTER_MAX_VERTICES, VirtualGeometry::CLUSTER_MAX_TRIANGLES);
	LocalVector<meshopt_Meshlet> meshlets;
	meshlets.resize_initialized(max_meshlets);
	LocalVector<unsigned int> meshlet_vertices;
	meshlet_vertices.resize_initialized(p_indices.size());
	LocalVector<unsigned char> meshlet_triangles;
	meshlet_triangles.resize_initialized(p_indices.size());

	const size_t count = meshopt_buildMeshlets(meshlets.ptr(), meshlet_vertices.ptr(), meshlet_triangles.ptr(), p_indices.ptr(), p_indices.size(), p_positions, p_vertex_count, sizeof(float) * 3, VirtualGeometry::CLUSTER_MAX_VERTICES, VirtualGeometry::CLUSTER_MAX_TRIANGLES, 0.0f);

	for (size_t m = 0; m < count; m++) {
		const meshopt_Meshlet &ml = meshlets[m];
		BuildCluster c;
		c.indices.resize_initialized(ml.triangle_count * 3);
		for (uint32_t i = 0; i < ml.triangle_count * 3; i++) {
			c.indices[i] = meshlet_vertices[ml.vertex_offset + meshlet_triangles[ml.triangle_offset + i]];
		}
		const meshopt_Bounds b = meshopt_computeClusterBounds(c.indices.ptr(), c.indices.size(), p_positions, p_vertex_count, sizeof(float) * 3);
		c.bounds[0] = b.center[0];
		c.bounds[1] = b.center[1];
		c.bounds[2] = b.center[2];
		c.bounds[3] = b.radius;
		c.level = p_level;
		if (p_leaf) {
			memcpy(c.lod, c.bounds, sizeof(c.lod));
			c.self_error = 0.0f;
		} else {
			memcpy(c.lod, p_lod_sphere, sizeof(c.lod));
			c.self_error = p_lod_error;
		}
		r_out.push_back(std::move(c));
	}
}

} // namespace

Vector<uint8_t> VirtualGeometryBuilder::build(const Vector3 *p_positions, uint32_t p_vertex_count, const Vector3 *p_normals, const Vector2 *p_uvs, const uint32_t *p_indices, uint32_t p_index_count) {
	using namespace VirtualGeometry;

	ERR_FAIL_COND_V(p_vertex_count == 0 || p_index_count < 3 || p_index_count % 3 != 0, Vector<uint8_t>());

	LocalVector<float> positions;
	positions.resize_initialized((size_t)p_vertex_count * 3);
	for (uint32_t i = 0; i < p_vertex_count; i++) {
		positions[i * 3 + 0] = p_positions[i].x;
		positions[i * 3 + 1] = p_positions[i].y;
		positions[i * 3 + 2] = p_positions[i].z;
	}

	// Attributes steer the simplifier away from collapsing across a seam or a crease. Few and light: the error it
	// returns is what the renderer projects, and it should stay a mostly geometric distance.
	LocalVector<float> attributes;
	LocalVector<float> attribute_weights;
	uint32_t attribute_count = 0;
	if (p_normals) {
		attribute_count += 3;
		attribute_weights.push_back(0.25f);
		attribute_weights.push_back(0.25f);
		attribute_weights.push_back(0.25f);
	}
	if (p_uvs) {
		attribute_count += 2;
		attribute_weights.push_back(0.05f);
		attribute_weights.push_back(0.05f);
	}
	if (attribute_count) {
		attributes.resize_initialized((size_t)p_vertex_count * attribute_count);
		for (uint32_t i = 0; i < p_vertex_count; i++) {
			float *a = &attributes[(size_t)i * attribute_count];
			if (p_normals) {
				*a++ = p_normals[i].x;
				*a++ = p_normals[i].y;
				*a++ = p_normals[i].z;
			}
			if (p_uvs) {
				*a++ = p_uvs[i].x;
				*a++ = p_uvs[i].y;
			}
		}
	}

	// Vertices at the same position (a UV seam or a hard edge) must count as one when deciding which vertices are
	// shared between groups, or a seam between two groups would not be locked and the groups would crack apart.
	LocalVector<uint32_t> weld;
	weld.resize_initialized(p_vertex_count);
	meshopt_generatePositionRemap(weld.ptr(), positions.ptr(), p_vertex_count, sizeof(float) * 3);

	LocalVector<uint32_t> source(Span<uint32_t>(p_indices, p_index_count));

	LocalVector<BuildCluster> all;
	{
		const float zero[4] = {};
		cut_clusters(source, positions.ptr(), p_vertex_count, 0, zero, 0.0f, true, all);
	}
	const uint32_t leaf_count = all.size();

	LocalVector<uint32_t> current;
	current.resize_initialized(leaf_count);
	for (uint32_t i = 0; i < leaf_count; i++) {
		current[i] = i;
	}

	LocalVector<int32_t> owner;
	owner.resize_initialized(p_vertex_count);
	LocalVector<uint8_t> border;
	border.resize_initialized(p_vertex_count);
	LocalVector<uint8_t> lock;
	lock.resize_initialized(p_vertex_count);
	uint32_t level = 0;

	while (current.size() > 1 && level < 48) {
		// 1. Group neighboring clusters, about four to a group.
		LocalVector<uint32_t> welded_indices;
		LocalVector<uint32_t> counts;
		for (uint32_t ci : current) {
			counts.push_back(all[ci].indices.size());
			for (uint32_t v : all[ci].indices) {
				welded_indices.push_back(weld[v]);
			}
		}
		LocalVector<uint32_t> partition;
		partition.resize_initialized(current.size());
		const size_t group_count = meshopt_partitionClusters(partition.ptr(), welded_indices.ptr(), welded_indices.size(), counts.ptr(), current.size(), positions.ptr(), p_vertex_count, sizeof(float) * 3, 4);
		if (group_count >= current.size()) {
			break; // Nothing left to merge.
		}
		LocalVector<LocalVector<uint32_t>> groups;
		groups.resize(group_count);
		for (size_t i = 0; i < current.size(); i++) {
			groups[partition[i]].push_back(current[i]);
		}

		// 2. A vertex used by clusters of more than one group sits on a group border, and must not move.
		for (uint32_t i = 0; i < p_vertex_count; i++) {
			owner[i] = -1;
			border[i] = 0;
		}
		for (size_t g = 0; g < group_count; g++) {
			for (uint32_t ci : groups[g]) {
				for (uint32_t v : all[ci].indices) {
					const uint32_t w = weld[v];
					if (owner[w] == -1) {
						owner[w] = (int32_t)g;
					} else if (owner[w] != (int32_t)g) {
						border[w] = 1;
					}
				}
			}
		}

		// 3. Merge, simplify to half, cut again.
		LocalVector<uint32_t> next;
		const uint32_t next_first = all.size();
		bool any_simplified = false;
		for (size_t g = 0; g < group_count; g++) {
			LocalVector<uint32_t> merged;
			for (uint32_t ci : groups[g]) {
				for (uint32_t v : all[ci].indices) {
					merged.push_back(v);
				}
			}
			for (uint32_t v : merged) {
				lock[v] = border[weld[v]] ? meshopt_SimplifyVertex_Lock : 0;
			}

			// The group's bounds: everything its clusters' geometry and their own LOD spheres cover.
			LocalVector<float> centers;
			LocalVector<float> radii;
			float max_child_error = 0.0f;
			for (uint32_t ci : groups[g]) {
				const BuildCluster &c = all[ci];
				for (int k = 0; k < 3; k++) {
					centers.push_back(c.bounds[k]);
				}
				for (int k = 0; k < 3; k++) {
					centers.push_back(c.lod[k]);
				}
				radii.push_back(c.bounds[3]);
				radii.push_back(c.lod[3]);
				max_child_error = MAX(max_child_error, c.self_error);
			}
			const meshopt_Bounds gb = meshopt_computeSphereBounds(centers.ptr(), radii.size(), sizeof(float) * 3, radii.ptr(), sizeof(float));
			const float group_sphere[4] = { gb.center[0], gb.center[1], gb.center[2], gb.radius };

			const size_t target = (merged.size() / 3 / 2) * 3;
			LocalVector<uint32_t> simplified;
			simplified.resize_initialized(merged.size());
			float simplify_error = 0.0f;
			const size_t new_count = meshopt_simplifyWithAttributes(simplified.ptr(), merged.ptr(), merged.size(), positions.ptr(), p_vertex_count, sizeof(float) * 3,
					attribute_count ? attributes.ptr() : nullptr, sizeof(float) * attribute_count, attribute_count ? attribute_weights.ptr() : nullptr, attribute_count,
					lock.ptr(), target, FLT_MAX, meshopt_SimplifyLockBorder | meshopt_SimplifySparse | meshopt_SimplifyErrorAbsolute, &simplify_error);

			for (uint32_t v : merged) {
				lock[v] = 0;
			}

			// A group that would not get under 85% of its size (locked on all sides) stays as it is: its clusters keep
			// FLT_MAX as the parent error and are drawn whenever their own error is acceptable.
			if (new_count == 0 || new_count > merged.size() * 85 / 100) {
				continue;
			}
			simplified.resize(new_count);
			any_simplified = true;

			// Monotonic up the DAG, with a hair of margin so a parent never ties its children.
			const float group_error = MAX(simplify_error, max_child_error) * 1.0001f + 1e-7f;
			for (uint32_t ci : groups[g]) {
				memcpy(all[ci].parent, group_sphere, sizeof(group_sphere));
				all[ci].parent_error = group_error;
			}
			const size_t before = all.size();
			cut_clusters(simplified, positions.ptr(), p_vertex_count, level + 1, group_sphere, group_error, false, all);
			for (size_t k = before; k < all.size(); k++) {
				next.push_back(k);
			}
		}
		(void)next_first;
		if (!any_simplified || next.is_empty()) {
			break;
		}
		// Clusters of groups that did not simplify are final. They stay out of the next level.
		if (next.size() >= current.size()) {
			// No progress: stop with these as roots, rather than loop on a mesh that will not reduce.
			break;
		}
		current = next;
		level++;
	}

	Header header;
	header.cluster_count = all.size();
	header.leaf_cluster_count = leaf_count;
	header.level_count = level + 1;
	header.source_triangle_count = p_index_count / 3;
	header.source_vertex_count = p_vertex_count;

	Vector<Cluster> clusters;
	Vector<uint32_t> indices;
	clusters.resize(all.size());
	Cluster *cw = clusters.ptrw();
	for (size_t i = 0; i < all.size(); i++) {
		const BuildCluster &b = all[i];
		Cluster &c = cw[i];
		memcpy(c.bounds_center, b.bounds, sizeof(float) * 3);
		c.bounds_radius = b.bounds[3];
		memcpy(c.lod_center, b.lod, sizeof(float) * 3);
		c.lod_radius = b.lod[3];
		memcpy(c.parent_center, b.parent, sizeof(float) * 3);
		c.parent_radius = b.parent[3];
		c.self_error = b.self_error;
		c.parent_error = b.parent_error;
		c.first_index = indices.size();
		c.triangle_count_and_level = (uint32_t)(b.indices.size() / 3) | (b.level << 16);
		const int64_t at = indices.size();
		indices.resize(at + b.indices.size());
		memcpy(indices.ptrw() + at, b.indices.ptr(), b.indices.size() * sizeof(uint32_t));
	}
	header.index_count = indices.size();
	return serialize(header, clusters, indices);
}
