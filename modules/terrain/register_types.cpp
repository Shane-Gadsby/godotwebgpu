/**************************************************************************/
/*  register_types.cpp                                                    */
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

#include "register_types.h"

#include "heightmap_terrain_3d.h"
#include "terrain_layer.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

#if defined(TOOLS_ENABLED) && defined(RD_ENABLED)
#include "core/io/resource_loader.h"
#include "editor/editor_node.h"
#include "editor/export/scene_feature_texture_scan.h"
#include "editor/export/shader_baker/shader_baker_export_plugin.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/shader.h"
#include "servers/rendering/rendering_server.h"

// A terrain's shader is made when it enters the tree, for the quality tier and its number of layers, so the baker never
// meets it (webgpu_notes/TASKS.md, task 1208). The export makes, for the bake, the ones the project's scenes ask for:
// the project's tier, and the layer counts its saved terrains have. A terrain built by a script is not known here.
static LocalVector<Ref<Shader>> *terrain_bake_shaders = nullptr;
static HashSet<int> *terrain_bake_layer_counts = nullptr;
static int terrain_bake_quality = 1;

static bool _bake_terrain_wanted(const Ref<EditorExportPreset> &p_preset) {
	terrain_bake_quality = int(p_preset->get_project_setting("rendering/terrain/quality"));
	if (terrain_bake_layer_counts == nullptr) {
		terrain_bake_layer_counts = memnew(HashSet<int>);
	}
	terrain_bake_layer_counts->clear();
	for (const String &path : project_files_naming("HeightmapTerrain3D")) {
		const String ext = path.get_extension().to_lower();
		if (ext != "tscn" && ext != "scn") {
			continue;
		}
		const Ref<PackedScene> scene = ResourceLoader::load(path, "PackedScene");
		if (scene.is_null()) {
			continue;
		}
		const Ref<SceneState> state = scene->get_state();
		for (int i = 0; i < state->get_node_count(); i++) {
			if (state->get_node_type(i) != StringName("HeightmapTerrain3D")) {
				continue;
			}
			int count = 1;
			for (int j = 0; j < state->get_node_property_count(i); j++) {
				if (state->get_node_property_name(i, j) == StringName("layers")) {
					count = Array(state->get_node_property_value(i, j)).size();
				}
			}
			terrain_bake_layer_counts->insert(CLAMP(count, 1, HeightmapTerrain3D::MAX_LAYERS));
		}
	}
	if (terrain_bake_layer_counts->is_empty()) {
		memdelete(terrain_bake_layer_counts);
		terrain_bake_layer_counts = nullptr;
		return false;
	}
	return true;
}

static void _bake_terrain_set_created(bool p_create) {
	if (p_create) {
		terrain_bake_shaders = memnew(LocalVector<Ref<Shader>>);
		for (const int count : *terrain_bake_layer_counts) {
			Ref<Shader> shader;
			shader.instantiate();
			shader->set_code(HeightmapTerrain3D::build_shader_code(terrain_bake_quality, count));
			shader->get_rid(); // A Shader makes its server shader on the first ask for it.
			terrain_bake_shaders->push_back(shader);
		}
		RS::get_singleton()->sync();
	} else {
		if (terrain_bake_shaders) {
			memdelete(terrain_bake_shaders);
			terrain_bake_shaders = nullptr;
		}
		if (terrain_bake_layer_counts) {
			memdelete(terrain_bake_layer_counts);
			terrain_bake_layer_counts = nullptr;
		}
	}
}

static void _terrain_editor_init() {
	ShaderBakerExportPlugin::RunTimeShaders shaders;
	shaders.is_wanted = _bake_terrain_wanted;
	shaders.set_created = _bake_terrain_set_created;
	ShaderBakerExportPlugin::add_run_time_shaders(shaders);
}
#endif // TOOLS_ENABLED && RD_ENABLED

void initialize_terrain_module(ModuleInitializationLevel p_level) {
#if defined(TOOLS_ENABLED) && defined(RD_ENABLED)
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		EditorNode::add_init_callback(_terrain_editor_init);
	}
#endif
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(TerrainLayer);
		GDREGISTER_CLASS(HeightmapTerrain3D);

		GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/terrain/layer_texture_size", PROPERTY_HINT_ENUM, "512,1024,2048,4096"), 2048);
	}
}

void uninitialize_terrain_module(ModuleInitializationLevel p_level) {
}
