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

#include "weather_preset.h"
#ifndef _3D_DISABLED
#include "vehicle_spray_3d.h"
#include "weather_3d.h"
#include "weather_exclusion_3d.h"
#endif // _3D_DISABLED

#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"

#if defined(TOOLS_ENABLED) && defined(RD_ENABLED) && !defined(_3D_DISABLED)
#include "weather_shaders.h"

#include "editor/editor_node.h"
#include "editor/export/scene_feature_texture_scan.h"
#include "editor/export/shader_baker/shader_baker_export_plugin.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"
#include "servers/rendering/renderer_rd/scene_feature_textures.h"

// The rain, the lens drops and the spray are made by their nodes at run time, out of the project's sight, so the shader
// baker would never meet them and a web game would compile them on the first rainy frame (webgpu_notes/TASKS.md, task
// 1207). The export makes them in the editor for the bake instead, for a project that uses the weather.
static LocalVector<Ref<Shader>> *weather_bake_shaders = nullptr;
static VehicleSpray3D *weather_bake_spray = nullptr;

static bool _bake_weather_wanted(const Ref<EditorExportPreset> &p_preset) {
	return (scene_feature_textures_for_export(p_preset) & RendererRD::SceneFeatureTextures::WEATHER) != 0;
}

static void _bake_weather_set_created(bool p_create) {
	if (p_create) {
		weather_bake_shaders = memnew(LocalVector<Ref<Shader>>);
		for (const char *code : { weather_get_rain_shader_code(), weather_get_lens_shader_code(), weather_get_spray_shader_code() }) {
			Ref<Shader> shader;
			shader.instantiate();
			shader->set_code(code);
			shader->get_rid(); // A Shader makes its server shader on the first ask for it.
			weather_bake_shaders->push_back(shader);
		}
		// The spray's particle process material, which the baker builds with the other queued materials.
		weather_bake_spray = memnew(VehicleSpray3D);
		weather_bake_spray->configure_for_bake();
		RS::get_singleton()->sync();
	} else {
		if (weather_bake_spray) {
			memdelete(weather_bake_spray);
			weather_bake_spray = nullptr;
		}
		if (weather_bake_shaders) {
			memdelete(weather_bake_shaders);
			weather_bake_shaders = nullptr;
		}
	}
}

static void _weather_editor_init() {
	ShaderBakerExportPlugin::RunTimeShaders shaders;
	shaders.is_wanted = _bake_weather_wanted;
	shaders.set_created = _bake_weather_set_created;
	ShaderBakerExportPlugin::add_run_time_shaders(shaders);
}
#endif // TOOLS_ENABLED && RD_ENABLED && !_3D_DISABLED

void initialize_weather_module(ModuleInitializationLevel p_level) {
#if defined(TOOLS_ENABLED) && defined(RD_ENABLED) && !defined(_3D_DISABLED)
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		EditorNode::add_init_callback(_weather_editor_init);
	}
#endif
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(WeatherPreset);
#ifndef _3D_DISABLED
		GDREGISTER_CLASS(Weather3D);
		GDREGISTER_CLASS(WeatherExclusion3D);
		GDREGISTER_CLASS(VehicleSpray3D);
		// The weather as global shader parameters, so a game's own shaders (a vegetation sway, a wet decal) can read it:
		// `global uniform vec3 weather_wind;`. A Weather3D writes them every frame. Dormant, they hold zeros.
		if (RS::get_singleton() != nullptr) {
			RS::get_singleton()->global_shader_parameter_add("weather_wind", RSE::GLOBAL_VAR_TYPE_VEC3, Vector3());
			RS::get_singleton()->global_shader_parameter_add("weather_rain", RSE::GLOBAL_VAR_TYPE_FLOAT, 0.0f);
			RS::get_singleton()->global_shader_parameter_add("weather_wetness", RSE::GLOBAL_VAR_TYPE_FLOAT, 0.0f);
			Weather3D::globals_registered = true;
		}
#endif // _3D_DISABLED
	}
}

void uninitialize_weather_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
#ifndef _3D_DISABLED
		Weather3D::globals_registered = false;
#endif // _3D_DISABLED
	}
}
