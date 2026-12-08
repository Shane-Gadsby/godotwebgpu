/**************************************************************************/
/*  test_virtual_geometry_export.cpp                                      */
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

TEST_FORCE_LINK(test_virtual_geometry_export)

#ifdef TOOLS_ENABLED
#ifndef _3D_DISABLED

#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "editor/export/virtual_geometry_export_plugin.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/resources/3d/mesh_library.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/mesh.h"
#include "scene/resources/multimesh.h"
#include "scene/resources/packed_scene.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For gridmap and csg.

#ifdef MODULE_GRIDMAP_ENABLED
#include "modules/gridmap/grid_map.h"
#endif
#ifdef MODULE_CSG_ENABLED
#include "modules/csg/csg_shape.h"
#endif

// WebGPU fork: what an export does with virtual geometry's page files, and the data a mesh keeps on the renderer that has none
// (the editor's headless import is one: it must make the same page file as a windowed one).
namespace TestVirtualGeometryExport {

TEST_CASE("[Editor][VirtualGeometryExport] Only the web is a platform that has no virtual geometry") {
	CHECK(VirtualGeometryExportPlugin::platform_lacks_virtual_geometry(HashSet<String>({ "web", "template", "release" })));
	CHECK_FALSE(VirtualGeometryExportPlugin::platform_lacks_virtual_geometry(HashSet<String>({ "linuxbsd", "linux", "x86_64", "template" })));
	CHECK_FALSE(VirtualGeometryExportPlugin::platform_lacks_virtual_geometry(HashSet<String>()));
}

TEST_CASE("[Editor][VirtualGeometryExport] An imported scene's page files are read from its import file") {
	const String scene = TestUtils::get_temp_path("vg_export_scene.glb");
	const String import_path = scene + ".import";

	Ref<ConfigFile> config;
	config.instantiate();
	config->set_value("remap", "importer", "scene");
	config->set_value("deps", "dest_files", Vector<String>({ "res://.godot/imported/a.scn", "res://.godot/imported/a.vgpages" }));
	REQUIRE(config->save(import_path) == OK);
	const Vector<String> files = VirtualGeometryExportPlugin::get_scene_page_files(scene);
	REQUIRE(files.size() == 1);
	CHECK(files[0] == "res://.godot/imported/a.vgpages");

	config->set_value("deps", "dest_files", Vector<String>({ "res://.godot/imported/a.scn" }));
	REQUIRE(config->save(import_path) == OK);
	CHECK(VirtualGeometryExportPlugin::get_scene_page_files(scene).is_empty());

	config->set_value("remap", "importer", "texture");
	config->set_value("deps", "dest_files", Vector<String>({ "res://.godot/imported/a.vgpages" }));
	REQUIRE(config->save(import_path) == OK);
	CHECK(VirtualGeometryExportPlugin::get_scene_page_files(scene).is_empty()); // Only a scene lists one.

	DirAccess::remove_absolute(import_path);
	CHECK(VirtualGeometryExportPlugin::get_scene_page_files(scene).is_empty());
}

TEST_CASE("[Editor][VirtualGeometryExport] A mesh with a page file has a whole copy that names none") {
	if (ArrayMesh::build_virtual_geometry_func == nullptr) {
		MESSAGE("The meshoptimizer module is not built in: nothing to test.");
		return;
	}
	Ref<SphereMesh> sphere;
	sphere.instantiate();
	sphere->set_radial_segments(48);
	sphere->set_rings(24);

	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, sphere->get_mesh_arrays());
	REQUIRE(mesh->generate_virtual_geometry() == OK);
	// The dummy renderer the tests (and a headless import) run on keeps the data too.
	CHECK(mesh->surface_has_virtual_geometry(0));

	const String page_path = TestUtils::get_temp_path("vg_export_mesh.vgpages");
	REQUIRE(mesh->save_virtual_geometry_pages(page_path, true) == OK);
	CHECK(mesh->has_virtual_geometry_page_file());
	CHECK(mesh->surface_has_virtual_geometry(0));

	Ref<ArrayMesh> whole = mesh->duplicate_without_virtual_geometry();
	REQUIRE(whole.is_valid());
	CHECK(whole != mesh);
	CHECK_FALSE(whole->has_virtual_geometry_page_file());
	CHECK_FALSE(whole->surface_has_virtual_geometry(0));
	CHECK(whole->get_surface_count() == 1);

	const Array expected = mesh->surface_get_arrays(0);
	const Array got = whole->surface_get_arrays(0);
	REQUIRE(expected.size() == got.size());
	CHECK(PackedVector3Array(got[Mesh::ARRAY_VERTEX]) == PackedVector3Array(expected[Mesh::ARRAY_VERTEX]));
	CHECK(PackedInt32Array(got[Mesh::ARRAY_INDEX]).size() == PackedInt32Array(expected[Mesh::ARRAY_INDEX]).size());
	CHECK(PackedInt32Array(got[Mesh::ARRAY_INDEX]).size() > 0);

	// Saved, the whole copy holds the arrays (the mesh that needs its file does not).
	const String external_path = TestUtils::get_temp_path("vg_export_external.res");
	const String whole_path = TestUtils::get_temp_path("vg_export_whole.res");
	REQUIRE(ResourceSaver::save(mesh, external_path) == OK);
	REQUIRE(ResourceSaver::save(whole, whole_path) == OK);
	const uint64_t external_size = FileAccess::get_file_as_bytes(external_path).size();
	const uint64_t whole_size = FileAccess::get_file_as_bytes(whole_path).size();
	CHECK(external_size > 0);
	CHECK(whole_size > external_size);

	DirAccess::remove_absolute(page_path);
	DirAccess::remove_absolute(external_path);
	DirAccess::remove_absolute(whole_path);
}

// A mesh like an import leaves: virtual geometry built, saved without its arrays, its page file named.
static Ref<ArrayMesh> _make_paged_mesh(const String &p_name, Vector<String> &r_page_paths) {
	Ref<SphereMesh> sphere;
	sphere.instantiate();
	sphere->set_radial_segments(48);
	sphere->set_rings(24);
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, sphere->get_mesh_arrays());
	REQUIRE(mesh->generate_virtual_geometry() == OK);
	const String page_path = TestUtils::get_temp_path("vg_export_" + p_name + ".vgpages");
	REQUIRE(mesh->save_virtual_geometry_pages(page_path, true) == OK);
	r_page_paths.push_back(page_path);
	return mesh;
}

static bool _is_whole(const Ref<Mesh> &p_mesh) {
	Ref<ArrayMesh> array_mesh = p_mesh;
	return array_mesh.is_valid() && !array_mesh->has_virtual_geometry_page_file() && array_mesh->get_surface_count() == 1 && !array_mesh->surface_has_virtual_geometry(0);
}

TEST_CASE("[Editor][VirtualGeometryExport] Every mesh reachable from a scene is made whole, shared ones once") {
	if (ArrayMesh::build_virtual_geometry_func == nullptr) {
		MESSAGE("The meshoptimizer module is not built in: nothing to test.");
		return;
	}
	Vector<String> pages;
	Ref<ArrayMesh> shared = _make_paged_mesh("shared", pages);
	Ref<ArrayMesh> in_multi = _make_paged_mesh("multi", pages);
	Ref<ArrayMesh> in_array = _make_paged_mesh("array", pages);
	Ref<ArrayMesh> in_dict = _make_paged_mesh("dict", pages);
	Ref<ArrayMesh> in_nested = _make_paged_mesh("nested", pages);
	Ref<ArrayMesh> in_library = _make_paged_mesh("library", pages);
	Ref<ArrayMesh> in_csg = _make_paged_mesh("csg", pages);
	Ref<SphereMesh> plain;
	plain.instantiate();

	Node3D *root = memnew(Node3D);
	root->set_name("Root");

	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(shared);
	root->add_child(instance);

	// The same mesh again in a MultiMesh, and one only a MultiMesh holds (what a post-import script builds).
	Ref<MultiMesh> multi_shared;
	multi_shared.instantiate();
	multi_shared->set_mesh(shared);
	MultiMeshInstance3D *multi_instance = memnew(MultiMeshInstance3D);
	multi_instance->set_multimesh(multi_shared);
	root->add_child(multi_instance);

	Ref<MultiMesh> multi;
	multi.instantiate();
	multi->set_mesh(in_multi);
	MultiMeshInstance3D *other_multi_instance = memnew(MultiMeshInstance3D);
	other_multi_instance->set_multimesh(multi);
	root->add_child(other_multi_instance);

	// Meshes in what a script keeps (exported variables are properties; a node's metadata is the same kind of Variant), and a
	// resource inside another resource.
	Node3D *holder = memnew(Node3D);
	Array array;
	array.push_back(in_array);
	array.push_back(plain);
	holder->set_meta("meshes", array);
	Dictionary dict;
	dict["mesh"] = in_dict;
	holder->set_meta("table", dict);
	Ref<MultiMesh> nested_multi;
	nested_multi.instantiate();
	nested_multi->set_mesh(in_nested);
	Array nested_array;
	nested_array.push_back(nested_multi);
	holder->set_meta("resources", nested_array);
	root->add_child(holder);

#ifdef MODULE_GRIDMAP_ENABLED
	Ref<MeshLibrary> library;
	library.instantiate();
	library->create_item(0);
	library->set_item_mesh(0, in_library);
	GridMap *grid_map = memnew(GridMap);
	grid_map->set_mesh_library(library);
	root->add_child(grid_map);
#endif
#ifdef MODULE_CSG_ENABLED
	CSGMesh3D *csg = memnew(CSGMesh3D);
	csg->set_mesh(in_csg);
	root->add_child(csg);
#endif

	CHECK(VirtualGeometryExportPlugin::make_meshes_whole(root));

	CHECK(_is_whole(instance->get_mesh()));
	CHECK(instance->get_mesh() != shared);
	CHECK(multi_shared->get_mesh() == instance->get_mesh()); // One copy for the mesh, as the scene shared it.
	CHECK(_is_whole(multi->get_mesh()));
	CHECK(_is_whole(Ref<Mesh>(Array(holder->get_meta("meshes"))[0])));
	CHECK(Array(holder->get_meta("meshes"))[1] == Variant(plain)); // A mesh with nothing to do is left alone.
	CHECK(_is_whole(Ref<Mesh>(Dictionary(holder->get_meta("table"))["mesh"])));
	CHECK(_is_whole(nested_multi->get_mesh()));
#ifdef MODULE_GRIDMAP_ENABLED
	CHECK(_is_whole(library->get_item_mesh(0)));
#endif
#ifdef MODULE_CSG_ENABLED
	CHECK(_is_whole(csg->get_mesh()));
#endif

	for (int i = 0; i < root->get_child_count(); i++) {
		root->get_child(i)->set_owner(root); // What a pack saves.
	}

	// Saved as the export does and loaded again, the scene holds the whole meshes.
	Ref<PackedScene> packed;
	packed.instantiate();
	REQUIRE(packed->pack(root) == OK);
	const String scene_path = TestUtils::get_temp_path("vg_export_whole_scene.scn");
	REQUIRE(ResourceSaver::save(packed, scene_path) == OK);
	Ref<PackedScene> loaded = ResourceLoader::load(scene_path, "PackedScene", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	Node *loaded_root = loaded->instantiate();
	REQUIRE(loaded_root != nullptr);
	MeshInstance3D *loaded_instance = Object::cast_to<MeshInstance3D>(loaded_root->get_child(0));
	REQUIRE(loaded_instance != nullptr);
	CHECK(_is_whole(loaded_instance->get_mesh()));
	CHECK(loaded_instance->get_mesh()->surface_get_arrays(0).size() > 0);
	MultiMeshInstance3D *loaded_multi = Object::cast_to<MultiMeshInstance3D>(loaded_root->get_child(2));
	REQUIRE(loaded_multi != nullptr);
	CHECK(_is_whole(loaded_multi->get_multimesh()->get_mesh()));
	Array loaded_meshes = loaded_root->get_child(3)->get_meta("meshes");
	CHECK(_is_whole(Ref<Mesh>(loaded_meshes[0])));
	memdelete(loaded_root);

	// Nothing left to change the second time.
	CHECK_FALSE(VirtualGeometryExportPlugin::make_meshes_whole(root));

	memdelete(root);
	DirAccess::remove_absolute(scene_path);
	for (const String &page : pages) {
		DirAccess::remove_absolute(page);
	}
}

} // namespace TestVirtualGeometryExport

#endif // _3D_DISABLED
#endif // TOOLS_ENABLED
