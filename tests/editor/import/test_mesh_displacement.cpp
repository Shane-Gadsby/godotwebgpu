/**************************************************************************/
/*  test_mesh_displacement.cpp                                            */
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

TEST_FORCE_LINK(test_mesh_displacement)

#ifdef TOOLS_ENABLED
#ifndef _3D_DISABLED

#include "core/io/dir_access.h"
#include "core/templates/hash_map.h"
#include "editor/import/3d/mesh_displacement.h"
#include "editor/import/3d/resource_importer_scene.h"
#include "scene/resources/material.h"
#include "tests/test_utils.h"

namespace TestMeshDisplacement {

// A 2 m square in the XZ plane facing up, UVs from 0 to 1.
static Array _plane() {
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = Vector<Vector3>({ Vector3(-1, 0, -1), Vector3(1, 0, -1), Vector3(-1, 0, 1), Vector3(1, 0, 1) });
	arrays[Mesh::ARRAY_NORMAL] = Vector<Vector3>({ Vector3(0, 1, 0), Vector3(0, 1, 0), Vector3(0, 1, 0), Vector3(0, 1, 0) });
	arrays[Mesh::ARRAY_TEX_UV] = Vector<Vector2>({ Vector2(0, 0), Vector2(1, 0), Vector2(0, 1), Vector2(1, 1) });
	arrays[Mesh::ARRAY_INDEX] = Vector<int>({ 0, 1, 2, 1, 3, 2 });
	return arrays;
}

// A box with unequal sides and split normals and UVs at its edges, wound as Godot winds front faces.
static Array _box(const Vector3 &p_half) {
	Vector<Vector3> vertices;
	Vector<Vector3> normals;
	Vector<Vector2> uvs;
	Vector<int> indices;
	for (int axis = 0; axis < 3; axis++) {
		for (int side = -1; side <= 1; side += 2) {
			Vector3 normal;
			normal[axis] = side;
			Vector3 u;
			u[(axis + 1) % 3] = 1;
			const Vector3 v = normal.cross(u);
			const int first = vertices.size();
			for (int i = 0; i < 4; i++) {
				const Vector2 uv(i & 1, i >> 1);
				vertices.push_back((normal + u * (uv.x * 2 - 1) + v * (uv.y * 2 - 1)) * p_half);
				normals.push_back(normal);
				uvs.push_back(uv);
			}
			for (int k : { 0, 2, 1, 1, 2, 3 }) {
				indices.push_back(first + k);
			}
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_INDEX] = indices;
	return arrays;
}

static Ref<ImporterMesh> _mesh(const Array &p_arrays, const Ref<Material> &p_material = Ref<Material>()) {
	Ref<ImporterMesh> mesh;
	mesh.instantiate();
	mesh->add_surface(Mesh::PRIMITIVE_TRIANGLES, p_arrays, TypedArray<Array>(), Dictionary(), p_material);
	return mesh;
}

// Height 0 at U = 0 rising evenly to 1 at U = 1, between the first and last texel centers.
static Ref<Image> _ramp() {
	Ref<Image> image = Image::create_empty(256, 4, false, Image::FORMAT_RF);
	for (int y = 0; y < 4; y++) {
		for (int x = 0; x < 256; x++) {
			image->set_pixel(x, y, Color(x / 255.0f, 0, 0));
		}
	}
	return image;
}

static Ref<Image> _bumps() {
	Ref<Image> image = Image::create_empty(64, 64, false, Image::FORMAT_RF);
	for (int y = 0; y < 64; y++) {
		for (int x = 0; x < 64; x++) {
			image->set_pixel(x, y, Color(0.5f + 0.5f * Math::sin(x * 0.7f) * Math::cos(y * 0.45f), 0, 0));
		}
	}
	return image;
}

// How many triangles use each edge, by the positions of its ends: 2 everywhere on a watertight surface.
struct Edges {
	int open = 0;
	int shared = 0;
	int overused = 0;
	float longest = 0.0f;
	LocalVector<Pair<Vector3, Vector3>> open_edges;
};

static Edges _edges(const Ref<ImporterMesh> &p_mesh) {
	HashMap<Vector3, int> welded;
	HashMap<uint64_t, int> uses;
	HashMap<uint64_t, Pair<Vector3, Vector3>> ends;
	Edges edges;
	for (int s = 0; s < p_mesh->get_surface_count(); s++) {
		const Array arrays = p_mesh->get_surface_arrays(s);
		const Vector<Vector3> vertices = arrays[Mesh::ARRAY_VERTEX];
		const Vector<int> indices = arrays[Mesh::ARRAY_INDEX];
		for (int t = 0; t < indices.size(); t += 3) {
			for (int k = 0; k < 3; k++) {
				const Vector3 a = vertices[indices[t + k]];
				const Vector3 b = vertices[indices[t + (k + 1) % 3]];
				for (const Vector3 &v : { a, b }) {
					if (!welded.has(v)) {
						welded.insert(v, welded.size());
					}
				}
				const uint64_t ia = welded[a];
				const uint64_t ib = welded[b];
				const uint64_t key = (MIN(ia, ib) << 32) | MAX(ia, ib);
				uses[key]++;
				ends[key] = Pair<Vector3, Vector3>(a, b);
				edges.longest = MAX(edges.longest, a.distance_to(b));
			}
		}
	}
	for (const KeyValue<uint64_t, int> &kv : uses) {
		if (kv.value == 1) {
			edges.open++;
			edges.open_edges.push_back(ends[kv.key]);
		} else if (kv.value == 2) {
			edges.shared++;
		} else {
			edges.overused++;
		}
	}
	return edges;
}

TEST_CASE("[MeshDisplacement] Bilinear, repeating height samples") {
	const Ref<Image> ramp = _ramp();
	CHECK(MeshDisplacement::sample_height(ramp, Vector2(0.5f / 256, 0.3f)) == doctest::Approx(0.0f));
	CHECK(MeshDisplacement::sample_height(ramp, Vector2(255.5f / 256, 0.3f)) == doctest::Approx(1.0f));
	CHECK(MeshDisplacement::sample_height(ramp, Vector2(128.0f / 256, 0.3f)) == doctest::Approx(0.5f));
	CHECK(MeshDisplacement::sample_height(ramp, Vector2(1.0f + 128.0f / 256, -2.7f)) == doctest::Approx(0.5f));
	// Between the last texel and the first, over the repeat.
	CHECK(MeshDisplacement::sample_height(ramp, Vector2(0.0f, 0.3f)) == doctest::Approx(0.5f));
}

TEST_CASE("[MeshDisplacement] A plane takes the height map's shape with no new open edges") {
	const Ref<ImporterMesh> mesh = _mesh(_plane());
	MeshDisplacement::Settings settings;
	settings.height_map = _ramp();
	settings.scale = 0.5f;
	settings.mid_level = 0.0f;
	settings.edge_length = 0.1f;
	MeshDisplacement::Result result;
	String why;
	REQUIRE(MeshDisplacement::displace(mesh, settings, result, why) == OK);
	CHECK_FALSE(result.capped);
	CHECK(result.triangles > 500);

	const Array arrays = mesh->get_surface_arrays(0);
	const Vector<Vector3> vertices = arrays[Mesh::ARRAY_VERTEX];
	const Vector<Vector3> normals = arrays[Mesh::ARRAY_NORMAL];
	const Vector<Vector2> uvs = arrays[Mesh::ARRAY_TEX_UV];
	const Vector<int> indices = arrays[Mesh::ARRAY_INDEX];
	CHECK(result.triangles == indices.size() / 3);
	CHECK(result.vertices == vertices.size());

	AABB bounds(vertices[0], Vector3());
	float worst_height = 0.0f;
	for (int i = 0; i < vertices.size(); i++) {
		bounds.expand_to(vertices[i]);
		worst_height = MAX(worst_height, Math::abs(vertices[i].y - 0.5f * MeshDisplacement::sample_height(settings.height_map, uvs[i])));
	}
	CHECK(worst_height < 1e-5f);
	CHECK(bounds.position.x == doctest::Approx(-1.0f));
	CHECK(bounds.size.x == doctest::Approx(2.0f));
	CHECK(bounds.size.z == doctest::Approx(2.0f));
	CHECK(bounds.size.y > 0.45f);

	// Front faces stay up, and the normals of the slope lean towards the low side.
	for (int t = 0; t < indices.size(); t += 3) {
		const Vector3 a = vertices[indices[t]];
		REQUIRE((a - vertices[indices[t + 2]]).cross(a - vertices[indices[t + 1]]).y > 0.0f);
	}
	for (int i = 0; i < vertices.size(); i++) {
		if (Math::abs(vertices[i].x) < 0.5f) {
			CHECK(normals[i].x == doctest::Approx(-0.25f / Math::sqrt(1.0625f)).epsilon(0.02));
		}
	}

	const Edges edges = _edges(mesh);
	CHECK(edges.overused == 0);
	for (const Pair<Vector3, Vector3> &edge : edges.open_edges) {
		// (approximately: with precision=double the single precision weights leave the rim about 1e-8 off)
		const bool on_x = Math::is_equal_approx(Math::abs(edge.first.x), (real_t)1.0) && Math::is_equal_approx(edge.first.x, edge.second.x);
		const bool on_z = Math::is_equal_approx(Math::abs(edge.first.z), (real_t)1.0) && Math::is_equal_approx(edge.first.z, edge.second.z);
		REQUIRE((on_x || on_z));
	}
}

TEST_CASE("[MeshDisplacement] A closed box with hard edges and UV seams stays closed") {
	// Sides of three lengths, so neighbouring triangles want different numbers of segments.
	for (const float edge_length : { 0.04f, 0.11f, 0.3f, 0.55f, 1.0f }) {
		const Ref<ImporterMesh> mesh = _mesh(_box(Vector3(0.5f, 0.27f, 0.13f)));
		REQUIRE(_edges(mesh).open == 0);
		MeshDisplacement::Settings settings;
		settings.height_map = _bumps();
		settings.scale = 0.06f;
		settings.edge_length = edge_length;
		MeshDisplacement::Result result;
		String why;
		REQUIRE(MeshDisplacement::displace(mesh, settings, result, why) == OK);
		const Edges edges = _edges(mesh);
		CHECK_MESSAGE(edges.open == 0, vformat("edge length %f", edge_length));
		CHECK_MESSAGE(edges.overused == 0, vformat("edge length %f", edge_length));
		// Displacement may stretch an edge, by less than the slope of this map.
		CHECK(edges.longest < edge_length * 2.0f + 0.06f);
		// Every vertex of the arrays is used.
		const Array arrays = mesh->get_surface_arrays(0);
		const Vector<int> indices = arrays[Mesh::ARRAY_INDEX];
		LocalVector<bool> used;
		used.resize_initialized(PackedVector3Array(arrays[Mesh::ARRAY_VERTEX]).size());
		for (int index : indices) {
			used[index] = true;
		}
		for (uint32_t i = 0; i < used.size(); i++) {
			REQUIRE(used[i]);
		}
	}
}

TEST_CASE("[MeshDisplacement] Edges come down to the target length") {
	const Ref<ImporterMesh> mesh = _mesh(_plane());
	MeshDisplacement::Settings settings;
	settings.height_map = _ramp();
	settings.scale = 0.0f;
	settings.edge_length = 0.07f;
	MeshDisplacement::Result result;
	String why;
	REQUIRE(MeshDisplacement::displace(mesh, settings, result, why) == OK);
	CHECK(_edges(mesh).longest <= 0.07f * 1.2f);
}

TEST_CASE("[MeshDisplacement] The triangle limit lengthens the edges") {
	const Ref<ImporterMesh> mesh = _mesh(_plane());
	MeshDisplacement::Settings settings;
	settings.height_map = _bumps();
	settings.edge_length = 0.01f;
	settings.max_triangles = 5000;
	MeshDisplacement::Result result;
	String why;
	REQUIRE(MeshDisplacement::displace(mesh, settings, result, why) == OK);
	CHECK(result.capped);
	CHECK(result.wanted_triangles > 100000);
	CHECK(result.triangles <= 5000);
	CHECK(result.triangles > 3500);
	CHECK(result.edge_length > 0.01f);
}

TEST_CASE("[MeshDisplacement] The material's UV tiling applies to the height map") {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_uv1_offset(Vector3(0.25f, 0, 0));
	material->set_uv1_scale(Vector3(0, 1, 1));
	const Ref<ImporterMesh> mesh = _mesh(_plane(), material);
	MeshDisplacement::Settings settings;
	settings.height_map = _ramp();
	settings.scale = 1.0f;
	settings.mid_level = 0.0f;
	settings.edge_length = 0.5f;
	MeshDisplacement::Result result;
	String why;
	REQUIRE(MeshDisplacement::displace(mesh, settings, result, why) == OK);
	const float expected = MeshDisplacement::sample_height(settings.height_map, Vector2(0.25f, 0.5f));
	for (const Vector3 &vertex : PackedVector3Array(mesh->get_surface_arrays(0)[Mesh::ARRAY_VERTEX])) {
		CHECK(vertex.y == doctest::Approx(expected));
	}
	CHECK(mesh->get_surface_material(0) == material);
}

TEST_CASE("[MeshDisplacement] A mesh that cannot be displaced is left as it was") {
	Array arrays = _plane();
	arrays[Mesh::ARRAY_TEX_UV] = Variant();
	const Ref<ImporterMesh> mesh = _mesh(arrays);
	MeshDisplacement::Settings settings;
	settings.height_map = _ramp();
	MeshDisplacement::Result result;
	String why;
	CHECK(MeshDisplacement::displace(mesh, settings, result, why) != OK);
	CHECK(why.contains("UV"));
	CHECK(PackedVector3Array(mesh->get_surface_arrays(0)[Mesh::ARRAY_VERTEX]).size() == 4);
}

TEST_CASE("[SceneTree][MeshDisplacement] The import options read the height map's file and displace") {
	const String path = TestUtils::get_temp_path("displacement_ramp.png");
	Ref<Image> image = _ramp();
	image->convert(Image::FORMAT_L8);
	REQUIRE(image->save_png(path) == OK);

	Dictionary options;
	const Ref<ImporterMesh> mesh = _mesh(_plane());
	CHECK_FALSE(ResourceImporterScene::displace_mesh(mesh, options));
	options["generate/displacement/height_map"] = path;
	options["generate/displacement/scale"] = 0.2;
	options["generate/displacement/mid_level"] = 0.0;
	options["generate/displacement/edge_length_mm"] = 50.0;
	CHECK(ResourceImporterScene::displace_mesh(mesh, options));
	float highest = 0.0f;
	for (const Vector3 &vertex : PackedVector3Array(mesh->get_surface_arrays(0)[Mesh::ARRAY_VERTEX])) {
		highest = MAX(highest, vertex.y);
	}
	CHECK(highest > 0.17f);
	CHECK(highest <= 0.2f);
}

} // namespace TestMeshDisplacement

#endif // _3D_DISABLED
#endif // TOOLS_ENABLED
