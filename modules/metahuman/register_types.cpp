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

#include "metahuman_dna.h"
#include "metahuman_face_presets.h"
#include "metahuman_hair_shadow.h"
#include "metahuman_hair_simulator.h"
#include "metahuman_rig.h"
#include "metahuman_strand_data.h"
#include "metahuman_strand_effect.h"
#include "metahuman_strand_hair.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/editor_node.h"
#include "editor/editor_scene_importer_metahuman.h"
#include "editor/metahuman_clothing_binds.h"
#ifdef RD_ENABLED
#include "editor/export/shader_baker/shader_baker_export_plugin.h"

// Whether a game exported with p_preset draws strand hair, so its shaders have to be in the bake.
static bool _bake_strand_shaders(const Ref<EditorExportPreset> &p_preset) {
	return bool(p_preset->get_project_setting("rendering/hair/strand_pass")) && String(p_preset->get_project_setting("rendering/renderer/rendering_method")) == "forward_plus";
}
#endif

static void _editor_init() {
	Ref<EditorSceneFormatImporterMetaHuman> importer;
	importer.instantiate();
	ResourceImporterScene::add_scene_importer(importer);

	Ref<EditorScenePostImportPluginMetaHuman> clothing_binds;
	clothing_binds.instantiate();
	ResourceImporterScene::add_post_importer_plugin(clothing_binds);
}
#endif // TOOLS_ENABLED

void initialize_metahuman_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(MetaHumanDNA);
		GDREGISTER_CLASS(MetaHumanFacePresets);
		GDREGISTER_CLASS(MetaHumanRig);
		GDREGISTER_CLASS(MetaHumanHairSimulation);
		GDREGISTER_CLASS(MetaHumanHairSimulator);
		GDREGISTER_CLASS(MetaHumanHairDensity);
		GDREGISTER_CLASS(MetaHumanHairShadow);
		GDREGISTER_CLASS(MetaHumanStrandData);
		GDREGISTER_CLASS(MetaHumanStrandEffect);
		GDREGISTER_CLASS(MetaHumanStrandHair);
		// The strand hair pass in Forward+, for the characters imported with metahuman/hair/strand_pass.
		GLOBAL_DEF_BASIC("rendering/hair/strand_pass", false);
		// The quality tier: ribbons, strands at a third or half of the resolution, or every strand. Phones
		// stay on ribbons unless a project says otherwise.
		GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, "rendering/hair/strand_quality", PROPERTY_HINT_ENUM, "Ribbons:0,Low:3,Reduced:1,Full:2"), 2);
		GLOBAL_DEF("rendering/hair/strand_quality.mobile", 0);
		GLOBAL_DEF("rendering/hair/strand_quality.web_android", 0);
		GLOBAL_DEF("rendering/hair/strand_quality.web_ios", 0);
		// The sun's shadow of the strands comes from the strands, not from the ribbons' casters.
		GLOBAL_DEF("rendering/hair/strand_shadows", true);
		// Brows, lashes, beard, moustache and peach fuzz through the pass too, not as ribbons.
		GLOBAL_DEF("rendering/hair/strand_face_hair", true);
		// Where strands give way to ribbons, or ribbons to strands, by the head's size on screen.
		GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, "rendering/hair/strand_switch", PROPERTY_HINT_ENUM, "Never,Ribbons When Far,Strands When Far"), 1);
		GLOBAL_DEF_BASIC(PropertyInfo(Variant::FLOAT, "rendering/hair/strand_switch_screen_size", PROPERTY_HINT_RANGE, "0.005,1,0.001"), 0.03);
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_CLASS(EditorSceneFormatImporterMetaHuman);
		EditorNode::add_init_callback(_editor_init);
#ifdef RD_ENABLED
		ShaderBakerExportPlugin::RunTimeShaders strands;
		strands.is_wanted = _bake_strand_shaders;
		strands.set_created = MetaHumanStrandEffect::set_shaders_for_bake;
		strands.names = { "MetahumanStrandRasterShaderRD", "MetahumanStrandResolveShaderRD", "MetahumanStrandSolidShaderRD", "MetahumanStrandUpsampleShaderRD", "MetahumanStrandShadowShaderRD", "StrandHairCompositeShaderRD" };
		ShaderBakerExportPlugin::add_run_time_shaders(strands);
#endif
	}
#endif // TOOLS_ENABLED
}

void uninitialize_metahuman_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		MetaHumanStrandHair::cleanup();
	}
}
