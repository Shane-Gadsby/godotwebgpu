/**************************************************************************/
/*  virtual_geometry_export_plugin.cpp                                    */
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

#include "virtual_geometry_export_plugin.h"

#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/script_language.h"
#include "editor/file_system/editor_paths.h"
#include "editor/settings/editor_settings.h"
#include "scene/resources/packed_scene.h"

#ifndef _3D_DISABLED
#include "scene/resources/mesh.h"
#include "scene/resources/texture.h"
#endif // _3D_DISABLED

bool VirtualGeometryExportPlugin::platform_lacks_virtual_geometry(const HashSet<String> &p_features) {
	return p_features.has("web");
}

Vector<String> VirtualGeometryExportPlugin::get_scene_page_files(const String &p_scene_path) {
	Vector<String> files;
	const String import_path = p_scene_path + ".import";
	if (!FileAccess::exists(import_path)) {
		return files;
	}
	Ref<ConfigFile> config;
	config.instantiate();
	if (config->load(import_path) != OK || String(config->get_value("remap", "importer", "")) != "scene") {
		return files;
	}
	const Vector<String> dest_files = config->get_value("deps", "dest_files", Vector<String>());
	for (const String &file : dest_files) {
		if (file.has_extension("vgpages")) {
			files.push_back(file);
		}
	}
	return files;
}

#ifndef _3D_DISABLED
// Walks everything a scene saves and swaps each mesh that is saved without its arrays for a whole copy (one copy per mesh, as the
// scene shares them). A mesh is not only a MeshInstance3D's: a MultiMesh holds one (a post-import script builds those), a
// MeshLibrary or a CSGMesh3D holds one, and a script's exported variable or a node's metadata can hold one in an Array or a
// Dictionary. So every storable property of every node, and of every sub-resource the scene saves inside itself, is read.
class _WholeMeshes {
	HashMap<Ref<ArrayMesh>, Ref<ArrayMesh>> copies;
	HashSet<Object *> visited;
	bool changed = false;

	bool _visit_variant(Variant &r_value, int p_depth) {
		if (p_depth > 16) {
			return false;
		}
		switch (r_value.get_type()) {
			case Variant::OBJECT: {
				Resource *resource = Object::cast_to<Resource>(r_value.get_validated_object());
				if (resource == nullptr) {
					return false;
				}
				ArrayMesh *array_mesh = Object::cast_to<ArrayMesh>(resource);
				if (array_mesh != nullptr) {
					if (!array_mesh->has_virtual_geometry_page_file()) {
						return false;
					}
					Ref<ArrayMesh> mesh(array_mesh);
					if (!copies.has(mesh)) {
						copies[mesh] = mesh->duplicate_without_virtual_geometry();
					}
					if (copies[mesh].is_null()) {
						return false;
					}
					r_value = copies[mesh];
					return true;
				}
				// A resource of its own file is saved as a reference to it, and the meshes and textures hold none.
				if (!resource->is_built_in() || Object::cast_to<Mesh>(resource) || Object::cast_to<Texture>(resource) || Object::cast_to<Image>(resource) || Object::cast_to<Script>(resource)) {
					return false;
				}
				_visit_object(resource, p_depth + 1);
				return false;
			}
			case Variant::ARRAY: {
				Array array = r_value;
				for (int i = 0; i < array.size(); i++) {
					Variant element = array[i];
					if (_visit_variant(element, p_depth + 1)) {
						array[i] = element;
						changed = true;
					}
				}
				return false; // An array is held by reference: it holds the copies now.
			}
			case Variant::DICTIONARY: {
				Dictionary dictionary = r_value;
				for (const Variant &key : dictionary.get_key_list()) {
					Variant element = dictionary[key];
					if (_visit_variant(element, p_depth + 1)) {
						dictionary[key] = element;
						changed = true;
					}
				}
				return false;
			}
			default:
				return false;
		}
	}

	void _visit_object(Object *p_object, int p_depth) {
		if (!visited.insert(p_object)) {
			return;
		}
		List<PropertyInfo> properties;
		p_object->get_property_list(&properties);
		for (const PropertyInfo &property : properties) {
			if (!(property.usage & PROPERTY_USAGE_STORAGE) || (property.type != Variant::NIL && property.type != Variant::OBJECT && property.type != Variant::ARRAY && property.type != Variant::DICTIONARY) || property.name == "script") {
				continue;
			}
			bool valid = false;
			Variant value = p_object->get(property.name, &valid);
			if (valid && _visit_variant(value, p_depth)) {
				p_object->set(property.name, value);
				changed = true;
			}
		}
	}

public:
	bool is_changed() const { return changed; }

	void visit_node(Node *p_node) {
		_visit_object(p_node, 0);
		for (int i = 0; i < p_node->get_child_count(); i++) {
			visit_node(p_node->get_child(i));
		}
	}
};

bool VirtualGeometryExportPlugin::make_meshes_whole(Node *p_root) {
	_WholeMeshes whole;
	whole.visit_node(p_root);
	return whole.is_changed();
}
#else
bool VirtualGeometryExportPlugin::make_meshes_whole(Node *p_root) {
	return false;
}
#endif // _3D_DISABLED

// Packs the page files an imported scene names. They are not among the files an export packs (an import lists them as its files,
// which an export does not read), and a mesh saved without its arrays cannot load without them.
void VirtualGeometryExportPlugin::_add_page_files(const Vector<String> &p_files) {
	for (const String &file : p_files) {
		const Vector<uint8_t> data = FileAccess::get_file_as_bytes(file);
		if (data.is_empty()) {
			WARN_PRINT(vformat("Virtual geometry: the page file '%s' is missing or empty; reimport the scene that has it, or its meshes will not load.", file));
			continue;
		}
		add_file(file, data, false);
	}
}

// The scene with whole meshes, saved as a binary scene; empty if it could not be made.
Vector<uint8_t> VirtualGeometryExportPlugin::_make_whole_scene(const String &p_path) {
#ifndef _3D_DISABLED
	Ref<PackedScene> scene = ResourceLoader::load(p_path, "PackedScene", ResourceFormatLoader::CACHE_MODE_IGNORE);
	ERR_FAIL_COND_V_MSG(scene.is_null(), Vector<uint8_t>(), vformat("Virtual geometry: cannot load the scene '%s' to export it without its page file.", p_path));
	Node *root = scene->instantiate(PackedScene::GEN_EDIT_STATE_INSTANCE);
	ERR_FAIL_NULL_V(root, Vector<uint8_t>());
	if (!make_meshes_whole(root)) {
		memdelete(root);
		return Vector<uint8_t>();
	}
	Ref<PackedScene> whole;
	whole.instantiate();
	Error err = whole->pack(root);
	memdelete(root);
	ERR_FAIL_COND_V_MSG(err != OK, Vector<uint8_t>(), vformat("Virtual geometry: cannot pack the scene '%s' without its page file.", p_path));

	const String temp_path = EditorPaths::get_singleton()->get_temp_dir().path_join("vg-export-" + p_path.md5_text() + ".scn");
	// Compressed where the importer compressed the scene it replaces: whole meshes saved plain made a web export more than
	// twice the size of one without virtual geometry.
	int flags = 0;
	if (EditorSettings::get_singleton() && EDITOR_GET("filesystem/on_save/compress_binary_resources")) {
		flags |= ResourceSaver::FLAG_COMPRESS;
	}
	err = ResourceSaver::save(whole, temp_path, flags);
	ERR_FAIL_COND_V_MSG(err != OK, Vector<uint8_t>(), vformat("Virtual geometry: cannot save the scene '%s' without its page file.", p_path));
	const Vector<uint8_t> data = FileAccess::get_file_as_bytes(temp_path);
	DirAccess::remove_file_or_error(temp_path);
	return data;
#else
	return Vector<uint8_t>();
#endif // _3D_DISABLED
}

void VirtualGeometryExportPlugin::_export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) {
	if (p_type != "PackedScene") {
		return;
	}
	const Vector<String> page_files = get_scene_page_files(p_path);
	if (page_files.is_empty()) {
		return;
	}
	if (platform_lacks_virtual_geometry(p_features)) {
		const Vector<uint8_t> data = _make_whole_scene(p_path);
		if (!data.is_empty()) {
			// The scene's path leads to this one from now on, and the scene's .import file is not exported, so neither is the page file.
			add_file("res://.godot/exported/virtual_geometry/" + p_path.md5_text() + "-" + p_path.get_file().get_basename() + ".scn", data, true);
			return;
		}
		// Nothing was made (it is in the log): the scene goes as it is, with its file.
	}
	_add_page_files(page_files);
}
