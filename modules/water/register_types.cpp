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

#include "buoyancy_3d.h"
#include "sand_material_3d.h"
#include "ship_propulsion_3d.h"
#ifndef _3D_DISABLED
#include "swimmer_3d.h"
#include "water_surface_3d.h"
#endif // _3D_DISABLED

#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"

#if defined(TOOLS_ENABLED) && defined(RD_ENABLED) && !defined(_3D_DISABLED)
#include "sand_shaders.h"
#include "water_shaders.h"

#include "editor/editor_node.h"
#include "editor/export/scene_feature_texture_scan.h"
#include "editor/export/shader_baker/shader_baker_export_plugin.h"
#include "scene/resources/shader.h"

// The water and the sand make their shaders in code when the first node or material is made, out of the project's sight,
// so a web game would compile them in the frame that first draws them (webgpu_notes/TASKS.md, task 1208). The export
// makes them in the editor for the bake instead, for a project that names the class.
static LocalVector<Ref<Shader>> *water_bake_shaders = nullptr;
static LocalVector<Ref<Shader>> *sand_bake_shaders = nullptr;
// What the preset being exported asks for of the water's shaders, filled by _bake_water_wanted().
static bool water_bake_forward_plus = false;
static bool water_bake_without_fog = false;

static void _bake_make_shader(LocalVector<Ref<Shader>> *p_shaders, const String &p_code) {
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code(p_code);
	shader->get_rid(); // A Shader makes its server shader on the first ask for it.
	p_shaders->push_back(shader);
}

static bool _bake_water_wanted(const Ref<EditorExportPreset> &p_preset) {
	if (project_files_naming("WaterSurface3D").is_empty()) {
		return false;
	}
	water_bake_forward_plus = String(p_preset->get_project_setting("rendering/renderer/rendering_method")) == "forward_plus";
	// A property is only saved, or written in a script, when it is not left at its default.
	water_bake_without_fog = water_bake_forward_plus && !project_files_naming("receive_fog").is_empty();
	return true;
}

static void _bake_water_set_created(bool p_create) {
	if (p_create) {
		water_bake_shaders = memnew(LocalVector<Ref<Shader>>);
		if (water_bake_forward_plus) {
			_bake_make_shader(water_bake_shaders, water_get_surface_shader_code());
			_bake_make_shader(water_bake_shaders, water_get_underwater_shader_code(false));
			_bake_make_shader(water_bake_shaders, water_get_underwater_shader_code(true));
			if (water_bake_without_fog) {
				_bake_make_shader(water_bake_shaders, water_shader_code_without_fog(water_get_surface_shader_code()));
			}
		} else {
			// Without Forward+ there is no ocean, only the flat plane.
			_bake_make_shader(water_bake_shaders, water_get_fallback_shader_code());
		}
		RS::get_singleton()->sync();
	} else if (water_bake_shaders) {
		memdelete(water_bake_shaders);
		water_bake_shaders = nullptr;
	}
}

static bool _bake_sand_wanted(const Ref<EditorExportPreset> &p_preset) {
	return !project_files_naming("SandMaterial3D").is_empty();
}

static void _bake_sand_set_created(bool p_create) {
	if (p_create) {
		sand_bake_shaders = memnew(LocalVector<Ref<Shader>>);
		_bake_make_shader(sand_bake_shaders, sand_get_shader_code());
		RS::get_singleton()->sync();
	} else if (sand_bake_shaders) {
		memdelete(sand_bake_shaders);
		sand_bake_shaders = nullptr;
	}
}

static void _water_editor_init() {
	ShaderBakerExportPlugin::RunTimeShaders water;
	water.is_wanted = _bake_water_wanted;
	water.set_created = _bake_water_set_created;
	ShaderBakerExportPlugin::add_run_time_shaders(water);
	ShaderBakerExportPlugin::RunTimeShaders sand;
	sand.is_wanted = _bake_sand_wanted;
	sand.set_created = _bake_sand_set_created;
	ShaderBakerExportPlugin::add_run_time_shaders(sand);
}
#endif // TOOLS_ENABLED && RD_ENABLED && !_3D_DISABLED

void initialize_water_module(ModuleInitializationLevel p_level) {
#if defined(TOOLS_ENABLED) && defined(RD_ENABLED) && !defined(_3D_DISABLED)
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		EditorNode::add_init_callback(_water_editor_init);
	}
#endif
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
#ifndef _3D_DISABLED
		GDREGISTER_CLASS(WaterSurface3D);
#endif // _3D_DISABLED
		GDREGISTER_CLASS(SandMaterial3D);
		// The shore's data for materials that are not the water (a beach), as global shader parameters: a material that
		// says `global uniform sampler2D water_shore_swash;` finds them whether or not a WaterSurface3D has started yet.
		// A WaterSurface3D writes them (see WaterSurface3D::_publish_shore_globals()). Dormant, they hold zeros.
		if (RS::get_singleton() != nullptr) {
			RS::get_singleton()->global_shader_parameter_add("water_shore_rect", RSE::GLOBAL_VAR_TYPE_VEC4, Vector4(0, 0, 0, 0));
			RS::get_singleton()->global_shader_parameter_add("water_shore_swash", RSE::GLOBAL_VAR_TYPE_SAMPLER2D, RID());
			RS::get_singleton()->global_shader_parameter_add("water_sea_level", RSE::GLOBAL_VAR_TYPE_FLOAT, 0.0f);
		}
#ifndef _3D_DISABLED
		GDREGISTER_CLASS(Swimmer3D);
#endif // _3D_DISABLED
#ifndef PHYSICS_3D_DISABLED
		GDREGISTER_CLASS(Buoyancy3D);
		GDREGISTER_CLASS(ShipPropulsion3D);
#endif // PHYSICS_3D_DISABLED
	}
}

void uninitialize_water_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
#ifndef _3D_DISABLED
		WaterSurface3D::cleanup_statics();
#endif // _3D_DISABLED
		SandMaterial3D::cleanup_statics();
	}
}
