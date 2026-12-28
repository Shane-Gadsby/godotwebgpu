/**************************************************************************/
/*  test_virtual_geometry_import.cpp                                      */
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

TEST_FORCE_LINK(test_virtual_geometry_import)

#ifdef TOOLS_ENABLED
#ifndef _3D_DISABLED

#include "core/config/project_settings.h"
#include "editor/import/3d/resource_importer_scene.h"
#include "scene/resources/3d/importer_mesh.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

namespace TestVirtualGeometryImport {

// A flat grid of p_side * p_side quads.
static Array _grid(int p_side) {
	Vector<Vector3> vertices;
	for (int y = 0; y <= p_side; y++) {
		for (int x = 0; x <= p_side; x++) {
			vertices.push_back(Vector3(x, Math::sin(x * 0.3) * Math::sin(y * 0.2), y) / p_side);
		}
	}
	Vector<int> indices;
	for (int y = 0; y < p_side; y++) {
		for (int x = 0; x < p_side; x++) {
			const int i = y * (p_side + 1) + x;
			for (int index : { i, i + 1, i + p_side + 1, i + 1, i + p_side + 2, i + p_side + 1 }) {
				indices.push_back(index);
			}
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_INDEX] = indices;
	return arrays;
}

static Ref<ImporterMesh> _importer_mesh(int p_side, const Ref<Material> &p_material = Ref<Material>()) {
	Ref<ImporterMesh> mesh;
	mesh.instantiate();
	mesh->add_surface(Mesh::PRIMITIVE_TRIANGLES, _grid(p_side), TypedArray<Array>(), Dictionary(), p_material);
	return mesh;
}

static Ref<StandardMaterial3D> _material(BaseMaterial3D::Transparency p_transparency) {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_transparency(p_transparency);
	return material;
}

TEST_CASE("[SceneTree][VirtualGeometryImport] A mesh gets virtual geometry at the triangle threshold") {
	const int dense = 317; // 200,978 triangles.
	CHECK(ResourceImporterScene::set_mesh_virtual_geometry(_importer_mesh(dense), ResourceImporterScene::VIRTUAL_GEOMETRY_DEFAULT, 100000));
	CHECK_FALSE(ResourceImporterScene::set_mesh_virtual_geometry(_importer_mesh(dense), ResourceImporterScene::VIRTUAL_GEOMETRY_DEFAULT, 0));
	CHECK_FALSE(ResourceImporterScene::set_mesh_virtual_geometry(_importer_mesh(dense), ResourceImporterScene::VIRTUAL_GEOMETRY_DISABLE, 100000));
	CHECK(ResourceImporterScene::set_mesh_virtual_geometry(_importer_mesh(8), ResourceImporterScene::VIRTUAL_GEOMETRY_ENABLE, 0));
	// At the count, and one under it.
	CHECK(ResourceImporterScene::set_mesh_virtual_geometry(_importer_mesh(8), ResourceImporterScene::VIRTUAL_GEOMETRY_DEFAULT, 128));
	CHECK_FALSE(ResourceImporterScene::set_mesh_virtual_geometry(_importer_mesh(8), ResourceImporterScene::VIRTUAL_GEOMETRY_DEFAULT, 129));

	Ref<ImporterMesh> mesh = _importer_mesh(dense);
	ResourceImporterScene::set_mesh_virtual_geometry(mesh, ResourceImporterScene::VIRTUAL_GEOMETRY_DEFAULT, 100000);
	if (ArrayMesh::build_virtual_geometry_func) {
		CHECK(mesh->get_mesh()->surface_has_virtual_geometry(0));
	}
}

TEST_CASE("[SceneTree][VirtualGeometryImport] Surfaces that cannot be drawn are left without it") {
	String why;
	const int64_t vertices = 9;
	const int64_t indices = 24;
	auto triangles = [&](const Ref<Material> &p_material) {
		return ResourceImporterScene::get_virtual_geometry_surface_triangles(Mesh::PRIMITIVE_TRIANGLES, vertices, indices, p_material, &why);
	};
	CHECK(triangles(Ref<Material>()) == 8);
	CHECK(triangles(_material(BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR)) == 8);
	CHECK(triangles(_material(BaseMaterial3D::TRANSPARENCY_ALPHA)) == 0);
	CHECK(why == "its material is transparent");
	CHECK(triangles(_material(BaseMaterial3D::TRANSPARENCY_ALPHA_DEPTH_PRE_PASS)) == 0);
	Ref<StandardMaterial3D> additive = _material(BaseMaterial3D::TRANSPARENCY_DISABLED);
	additive->set_blend_mode(BaseMaterial3D::BLEND_MODE_ADD);
	CHECK(triangles(additive) == 0);
	Ref<StandardMaterial3D> billboard = _material(BaseMaterial3D::TRANSPARENCY_DISABLED);
	billboard->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
	CHECK(triangles(billboard) == 0);
	CHECK(why == "its material moves the vertices");
	Ref<ShaderMaterial> shader;
	shader.instantiate();
	CHECK(triangles(shader) == 0);
	CHECK(ResourceImporterScene::get_virtual_geometry_surface_triangles(Mesh::PRIMITIVE_LINES, vertices, indices, Ref<Material>()) == 0);

	// A transparent mesh is not turned on, however dense.
	CHECK_FALSE(ResourceImporterScene::set_mesh_virtual_geometry(_importer_mesh(317, _material(BaseMaterial3D::TRANSPARENCY_ALPHA)), ResourceImporterScene::VIRTUAL_GEOMETRY_DEFAULT, 100000));
	// Glass beside a dense body: the body gets the data and the glass does not.
	Ref<ImporterMesh> mixed = _importer_mesh(32);
	mixed->add_surface(Mesh::PRIMITIVE_TRIANGLES, _grid(32), TypedArray<Array>(), Dictionary(), _material(BaseMaterial3D::TRANSPARENCY_ALPHA));
	CHECK(ResourceImporterScene::set_mesh_virtual_geometry(mixed, ResourceImporterScene::VIRTUAL_GEOMETRY_DEFAULT, 2000));
	if (ArrayMesh::build_virtual_geometry_func) {
		CHECK(mixed->get_mesh()->surface_has_virtual_geometry(0));
		CHECK_FALSE(mixed->get_mesh()->surface_has_virtual_geometry(1));
	}
}

TEST_CASE("[SceneTree][VirtualGeometryImport] A file imported before the option keeps it off") {
	Ref<ResourceImporterScene> importer;
	importer.instantiate();
	List<ResourceImporter::ImportOption> options;
	importer->get_import_options("res://model.glb", &options);
	Variant new_file;
	for (const ResourceImporter::ImportOption &E : options) {
		if (E.option.name == "meshes/auto_virtual_geometry") {
			new_file = E.default_value;
		}
	}
	CHECK(new_file == Variant(true));

	HashMap<StringName, Variant> old_file;
	importer->handle_compatibility_options(old_file);
	CHECK(old_file["meshes/auto_virtual_geometry"] == Variant(false));
	HashMap<StringName, Variant> chosen;
	chosen["meshes/auto_virtual_geometry"] = true;
	importer->handle_compatibility_options(chosen);
	CHECK(chosen["meshes/auto_virtual_geometry"] == Variant(true));
}

TEST_CASE("[SceneTree][VirtualGeometryImport] The dock's summary counts what the options would build") {
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, _grid(32));
	const Variant before = GLOBAL_GET("rendering/virtual_geometry/import_above_triangles");
	HashMap<StringName, Variant> options;
	options["meshes/auto_virtual_geometry"] = true;

	ProjectSettings::get_singleton()->set_setting("rendering/virtual_geometry/import_above_triangles", 0);
	CHECK(ResourceImporterScene::get_virtual_geometry_summary(mesh, "PackedScene", options).is_empty());
	ProjectSettings::get_singleton()->set_setting("rendering/virtual_geometry/import_above_triangles", 1000);
	const String summary = ResourceImporterScene::get_virtual_geometry_summary(mesh, "PackedScene", options);
	CHECK_MESSAGE(summary.contains("1 mesh, 2048 triangles"), summary);
	// A scene writes a page file, which is most of the cost.
	CHECK(ResourceImporterScene::estimate_virtual_geometry_bytes(1000, 500, true) > ResourceImporterScene::estimate_virtual_geometry_bytes(1000, 500, false));
	CHECK(ResourceImporterScene::get_virtual_geometry_summary(mesh, "MeshLibrary", options).is_empty());
	options["meshes/auto_virtual_geometry"] = false;
	CHECK(ResourceImporterScene::get_virtual_geometry_summary(mesh, "PackedScene", options).is_empty());

	ProjectSettings::get_singleton()->set_setting("rendering/virtual_geometry/import_above_triangles", before);
}

} // namespace TestVirtualGeometryImport

#endif // _3D_DISABLED
#endif // TOOLS_ENABLED
