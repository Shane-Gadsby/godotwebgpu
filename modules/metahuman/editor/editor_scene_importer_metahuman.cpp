/**************************************************************************/
/*  editor_scene_importer_metahuman.cpp                                   */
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

#include "editor_scene_importer_metahuman.h"

#include "../metahuman_dna.h"
#include "../metahuman_hair_shadow.h"
#include "../metahuman_hair_simulator.h"
#include "../metahuman_rig.h"
#include "../metahuman_riglogic.h"
#include "../shaders/metahuman_hair_model.gen.h"
#include "metahuman_clothing_binds.h"
#include "metahuman_groom.h"
#include "metahuman_hair.h"
#include "metahuman_hair_shadow_import.h"
#include "metahuman_shaders.h"
#include "metahuman_shared_shader.h"
#include "metahuman_strand_import.h"
#include "metahuman_weight_fit.h"

#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/math/triangle_mesh.h"
#include "core/object/worker_thread_pool.h"
#include "editor/file_system/editor_file_system.h"
#include "scene/3d/importer_mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/resources/3d/importer_mesh.h"
#include "scene/resources/3d/skin.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/surface_tool.h"

#include "modules/modules_enabled.gen.h" // For fbx.

#include <iterator>

#ifdef MODULE_FBX_ENABLED
#include "modules/fbx/fbx_document.h"
#include "modules/fbx/fbx_state.h"
#endif

namespace {

// Marks the texture import settings this importer chose, so it applies them once and never
// overwrites what a user changed afterwards.
const String TEXTURE_GENERATOR_KEY = "metahuman_importer";
// Version of those settings. 2 added high quality compression for color maps.
const int TEXTURE_GENERATOR_VERSION = 2;

// Where the shaders every imported character shares are written (metahuman_shared_shader.h).
const String SHARED_SHADER_FOLDER = "res://metahuman_shaders";

// Where a scalp strand set thins to the next one, as shares of the handover distance: it starts, it has
// finished (short of the handover, since the shader's distance is not quite the renderer's), and the set is
// taken away, a little past where the next one appears.
const float THIN_FROM = 0.8f;
const float THIN_TO = 0.97f;
const float THIN_OVERLAP = 1.02f;
// The same for the handover into the shell, at the switch distance: the shell appears across it, and the last
// strand set thins to nothing from the switch distance on.
const float SHELL_APPEAR_FROM = 0.9f;
const float SHELL_APPEAR_TO = 1.05f;
const float SHELL_STRANDS_GONE = 1.15f;
// How far the shell is drawn in from the voxels round the strands, meters; its shadow copy goes less far.
const float SHELL_INSET = 0.008f;
const float SHADOW_SHELL_INSET = 0.006f;

// Default LOD switch distances in meters, scaled by the `lods/distance_scale` option. The face
// changes LOD sooner than the body: its LOD 0 alone is 840 joints and 24 k vertices.
const int FUZZ_POINTS = 3;
// Fuzz costs by its triangles whatever its size on screen, so it goes where it stops showing: it fades out from 0.6 to
// 0.9 m for the 75 degree lens and 1080 lines the distances are for (1.3 to 1.9 m at 40 degrees). There a pixel is over
// 1 mm and the hairs, 0.07 mm wide and 1.3 mm long, change some hundred pixels of the frame (task 1120).
const float FUZZ_DISTANCE = 0.75;
const float FUZZ_FADE = 0.15;
const float FACE_LOD_DISTANCES[] = { 1.5, 3.0, 5.0, 8.0, 12.0, 18.0, 26.0 };
const float BODY_LOD_DISTANCES[] = { 3.0, 8.0, 16.0 };

String _dna_string(const dna::StringView &p_view) {
	return String::utf8(p_view.data(), p_view.size());
}

struct LoadedDNA {
	rl4::ScopedPtr<rl4::MemoryStream> stream;
	rl4::ScopedPtr<rl4::BinaryStreamReader> reader;
	Ref<MetaHumanDNA> runtime;
	// DNA joint index -> skeleton bone index.
	Vector<int> joint_bones;
};

bool _load_dna(const String &p_path, LoadedDNA &r_dna) {
	const PackedByteArray bytes = FileAccess::get_file_as_bytes(p_path);
	ERR_FAIL_COND_V_MSG(bytes.is_empty(), false, vformat("MetaHuman: could not read '%s'.", p_path));

	r_dna.stream = rl4::makeScoped<rl4::MemoryStream>(bytes.size());
	r_dna.stream->write(reinterpret_cast<const char *>(bytes.ptr()), bytes.size());
	r_dna.stream->seek(0);
	r_dna.reader = rl4::makeScoped<rl4::BinaryStreamReader>(r_dna.stream.get());
	r_dna.reader->read();
	ERR_FAIL_COND_V_MSG(!rl4::Status::isOk(), false, vformat("MetaHuman: could not read the DNA in '%s': %s", p_path, rl4::Status::get().message));

	r_dna.runtime.instantiate();
	r_dna.runtime->set_data(MetaHumanDNA::strip_geometry(bytes));
	ERR_FAIL_COND_V_MSG(!r_dna.runtime->is_valid(), false, vformat("MetaHuman: RigLogic could not load the rig in '%s'.", p_path));
	return true;
}

Variant _load_json(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return Variant();
	}
	const String text = FileAccess::get_file_as_string(p_path);
	JSON json;
	if (json.parse(text) != OK) {
		ERR_PRINT(vformat("MetaHuman: '%s' is not valid JSON (line %d: %s).", p_path, json.get_error_line(), json.get_error_message()));
		return Variant();
	}
	return json.get_data();
}

struct Context {
	String folder;
	HashMap<StringName, Variant> options;
	uint32_t flags = 0;

	Dictionary manifest;
	HashMap<String, Dictionary> material_defs; // By material id.
	HashMap<String, String> material_by_slot; // Material id by slot (`head_shader_shader`, ...).
	HashMap<String, Ref<Material>> materials; // By material id.
	HashMap<String, Ref<Shader>> shaders; // By kind.
	HashMap<String, Ref<Texture2D>> textures; // By path.

	Skeleton3D *skeleton = nullptr;
	Ref<Skin> skin;
	Vector<Transform3D> global_rests;

	Ref<Texture2D> wrinkle_masks;
	bool wrinkle_masks_loaded = false;
	// Unreal's pore mask and four pore normal maps (`PORE_MAPS`), empty without them.
	Vector<Ref<Texture2D>> pore_maps;
	bool pore_maps_loaded = false;

	// Head LOD 0, which groom roots bind to.
	MetaHumanSkinSurface head_surface;
	// The LOD 0 head, in millimetres, for the rays that find what of an eyeball the lids leave open.
	Ref<TriangleMesh> head_occluder;
	// The groom eyelashes replace the DNA's eyelash cards.
	bool groom_eyelashes = false;
	// Head LOD 0 positions, for fitting the hair colliders.
	LocalVector<Vector3> head_vertices;
	// Head LOD 0's surface, for the scalp mask's UVs.
	Array head_arrays;
	// The drawn grooms' strands, for the hair shadows: the scalp's, and all of them; and the roots the scalp mask shows.
	MetaHumanHairShadowImport::Strands scalp_strands;
	MetaHumanHairShadowImport::Strands all_strands;
	// By groom path, for the strand pass, where scalp_ribbons leaves out the mesh whose material it would copy.
	HashMap<String, Ref<ShaderMaterial>> strand_materials;
	LocalVector<Vector3> brow_roots;
	// Modifiers to add under the skeleton after MetaHumanRig.
	LocalVector<Node *> pending_modifiers;

	template <typename T>
	T option(const char *p_name, const T &p_default) const {
		const HashMap<StringName, Variant>::ConstIterator E = options.find(StringName(p_name));
		return E ? T(E->value) : p_default;
	}
};

// Skeleton --------------------------------------------------------------------------------------

void _add_joints(Context &p_ctx, LoadedDNA &p_dna) {
	const Vector<MetaHumanDNA::Joint> &joints = p_dna.runtime->get_joints();
	p_dna.joint_bones.resize(joints.size());
	for (int i = 0; i < joints.size(); i++) {
		const MetaHumanDNA::Joint &joint = joints[i];
		int bone = p_ctx.skeleton->find_bone(joint.name);
		if (bone < 0) {
			bone = p_ctx.skeleton->add_bone(joint.name);
			if (joint.parent >= 0) {
				// Parents come before children in DNA joint order.
				p_ctx.skeleton->set_bone_parent(bone, p_dna.joint_bones[joint.parent]);
			}
			p_ctx.skeleton->set_bone_rest(bone, Transform3D(Basis(joint.rotation).scaled_local(joint.scale), joint.translation));
			p_ctx.skeleton->set_bone_pose(bone, p_ctx.skeleton->get_bone_rest(bone));
		}
		// A joint already in the skeleton keeps the transform it was added with. That is the body's:
		// the head DNA stores its root (`spine_04`) in world space, and its other shared joints
		// match the body's.
		p_dna.joint_bones.write[i] = bone;
	}
}

void _finish_skeleton(Context &p_ctx) {
	const int bone_count = p_ctx.skeleton->get_bone_count();
	p_ctx.global_rests.resize(bone_count);
	for (int i = 0; i < bone_count; i++) {
		const int parent = p_ctx.skeleton->get_bone_parent(i);
		// Bones are added parent first, so the parent's global rest is already known.
		const Transform3D rest = p_ctx.skeleton->get_bone_rest(i);
		p_ctx.global_rests.write[i] = parent >= 0 ? p_ctx.global_rests[parent] * rest : rest;
	}
	// One skin for every mesh: the skeleton then updates a single render-server skeleton per frame,
	// however many LODs and clothes it drives. Bind index = bone index.
	p_ctx.skin.instantiate();
	for (int i = 0; i < bone_count; i++) {
		p_ctx.skin->add_named_bind(p_ctx.skeleton->get_bone_name(i), p_ctx.global_rests[i].affine_inverse());
	}
}

// Textures and materials ------------------------------------------------------------------------

enum TextureKind {
	TEXTURE_COLOR,
	TEXTURE_DATA,
	TEXTURE_NORMAL,
	// Data the shader multiplies up (the wrinkle maps), where block noise shows as much as in color.
	TEXTURE_DELTA,
};

Ref<Texture2D> _texture(Context &p_ctx, const String &p_relative_path, TextureKind p_kind) {
	const String path = p_ctx.folder.path_join(p_relative_path);
	if (const Ref<Texture2D> *existing = p_ctx.textures.getptr(path)) {
		return *existing;
	}
	if (!FileAccess::exists(path)) {
		WARN_PRINT(vformat("MetaHuman: texture '%s' is missing.", path));
		p_ctx.textures.insert(path, Ref<Texture2D>());
		return Ref<Texture2D>();
	}

	if (p_ctx.option("metahuman/textures/configure_import", true) && EditorFileSystem::get_singleton()) {
		int configured = 0; // Version of the settings the importer applied, 0 for none.
		Ref<ConfigFile> config;
		config.instantiate();
		if (config->load(path + ".import") == OK && config->has_section_key("remap", "generator_parameters")) {
			const Dictionary generator = config->get_value("remap", "generator_parameters");
			configured = generator.get(TEXTURE_GENERATOR_KEY, 0);
		}
		// BC1 (and its like) leaves 4x4 pixel blocks of color noise in smooth skin.
		const bool high_quality = (p_kind == TEXTURE_COLOR || p_kind == TEXTURE_DELTA) && bool(p_ctx.option("metahuman/textures/high_quality_color", true));
		HashMap<StringName, Variant> settings;
		if (configured == 0) {
			settings[SNAME("compress/mode")] = 2; // VRAM Compressed.
			settings[SNAME("mipmaps/generate")] = true;
			settings[SNAME("process/size_limit")] = p_ctx.option("metahuman/textures/max_size", 2048);
			if (p_kind == TEXTURE_NORMAL) {
				settings[SNAME("compress/normal_map")] = 1; // Enable.
				// Unreal's normal maps are in DirectX convention.
				settings[SNAME("process/normal_map_invert_y")] = true;
			}
			if (high_quality) {
				settings[SNAME("compress/high_quality")] = true;
			}
		} else if (configured < TEXTURE_GENERATOR_VERSION && high_quality) {
			// Imported by an older version: add only what is new, the rest is kept.
			settings[SNAME("compress/high_quality")] = true;
		}
		if (!settings.is_empty()) {
			Dictionary generator;
			generator[TEXTURE_GENERATOR_KEY] = TEXTURE_GENERATOR_VERSION;
			EditorFileSystem::get_singleton()->update_file(path);
			EditorFileSystem::get_singleton()->reimport_append(path, settings, String(), generator);
		}
	}

	Ref<Texture2D> texture = ResourceLoader::load(path, "Texture2D");
	if (texture.is_null()) {
		WARN_PRINT(vformat("MetaHuman: texture '%s' could not be loaded.", path));
	}
	p_ctx.textures.insert(path, texture);
	return texture;
}

// HAIR_BSDF with the hair model in its place.
String _hair_bsdf() {
	const String code = MetaHumanShaders::HAIR_BSDF;
	ERR_FAIL_COND_V_MSG(!code.contains("//HAIR_MODEL\n"), code, "MetaHuman: HAIR_BSDF no longer has the place the hair model goes.");
	return code.replace("//HAIR_MODEL\n", MetaHumanShaders::HAIR_MODEL);
}

Ref<Shader> _shader(Context &p_ctx, const String &p_kind) {
	if (const Ref<Shader> *existing = p_ctx.shaders.getptr(p_kind)) {
		return *existing;
	}
	String code;
	// The file the shader is shared through: options that change the source get a file of their own.
	String file = p_kind;
	if (p_kind.begins_with("skin")) {
		code = MetaHumanShaders::SKIN;
		if (p_kind.contains("_pores")) {
			const int fragment = code.find("void fragment()");
			const int detail = code.find(MetaHumanShaders::SKIN_DETAIL_LINE);
			const int metallic = code.find(MetaHumanShaders::SKIN_METALLIC_LINE);
			ERR_FAIL_COND_V_MSG(fragment < 0 || detail < 0 || metallic < 0, Ref<Shader>(), "MetaHuman: SKIN no longer has the places the pore code goes.");
			code = code.insert(metallic, MetaHumanShaders::SKIN_LIP_FRAGMENT);
			code = code.replace(MetaHumanShaders::SKIN_DETAIL_LINE, MetaHumanShaders::SKIN_PORE_FRAGMENT);
			code = code.insert(fragment, MetaHumanShaders::SKIN_PORE_UNIFORMS);
		}
		if (p_kind.begins_with("skin_wrinkles")) {
			const int fragment = code.find("void fragment()");
			const int detail = code.find(MetaHumanShaders::SKIN_DETAIL_Z_LINE);
			ERR_FAIL_COND_V_MSG(fragment < 0 || detail < 0, Ref<Shader>(), "MetaHuman: SKIN no longer has the places the wrinkle code goes.");
			code = code.substr(0, fragment) + MetaHumanShaders::SKIN_WRINKLE_UNIFORMS + code.substr(fragment, detail - fragment) +
					MetaHumanShaders::SKIN_WRINKLE_FRAGMENT + code.substr(detail);
		}
		if (!p_ctx.option("metahuman/materials/subsurface_scattering", true)) {
			code = code.replace(MetaHumanShaders::SKIN_SSS_LINES, "");
			file = p_kind + "_no_subsurface";
		}
		if (p_ctx.option("metahuman/hair/scalp_mask", true)) {
			ERR_FAIL_COND_V_MSG(!code.contains(MetaHumanShaders::SKIN_METALLIC_LINE), Ref<Shader>(), "MetaHuman: SKIN no longer has the place the scalp code goes.");
			code = code.insert(code.find(MetaHumanShaders::SKIN_METALLIC_LINE), MetaHumanShaders::SKIN_SCALP_FRAGMENT);
			code = code.insert(code.find("void fragment() {"), MetaHumanShaders::SKIN_SCALP_UNIFORMS);
			file += "_scalp";
		}
		if (p_ctx.option("metahuman/hair/skin_occlusion", true)) {
			ERR_FAIL_COND_V_MSG(!code.contains(MetaHumanShaders::SKIN_METALLIC_LINE), Ref<Shader>(), "MetaHuman: SKIN no longer has the place the hair occlusion goes.");
			code = code.insert(code.find(MetaHumanShaders::SKIN_METALLIC_LINE), String(MetaHumanShaders::SKIN_HAIR_OCCLUSION_FRAGMENT).replace("//HAIR_GRID_FRAGMENT", MetaHumanShaders::HAIR_GRID_FRAGMENT));
			code = code.insert(code.find("void fragment() {"), String(MetaHumanShaders::HAIR_GRID) + MetaHumanShaders::SKIN_HAIR_OCCLUSION_UNIFORMS);
			file += "_hair";
		}
	} else if (p_kind == "eye") {
		code = MetaHumanShaders::EYE;
		if (!p_ctx.option("metahuman/materials/subsurface_scattering", true) || !p_ctx.option("metahuman/materials/eye_scatter", true)) {
			code = code.replace(MetaHumanShaders::EYE_SSS_LINE, "");
			file = p_kind + "_no_subsurface";
		}
	} else if (p_kind == "eye_occlusion") {
		code = MetaHumanShaders::EYE_OCCLUSION;
		if (p_ctx.option("metahuman/hair/skin_occlusion", true)) {
			code = code.insert(code.rfind("}"), String(MetaHumanShaders::EYE_HAIR_OCCLUSION_FRAGMENT).replace("//HAIR_GRID_FRAGMENT", MetaHumanShaders::HAIR_GRID_FRAGMENT));
			code = code.insert(code.find("void fragment() {"), String(MetaHumanShaders::HAIR_GRID) + MetaHumanShaders::SKIN_HAIR_OCCLUSION_UNIFORMS);
			file += "_hair";
		}
	} else if (p_kind == "wet") {
		code = MetaHumanShaders::WET;
	} else if (p_kind == "teeth") {
		code = MetaHumanShaders::TEETH;
		if (!p_ctx.option("metahuman/materials/subsurface_scattering", true)) {
			code = code.replace(MetaHumanShaders::TEETH_SSS_LINE, "");
			file = p_kind + "_no_subsurface";
		}
	} else if (p_kind == "eyelashes") {
		code = MetaHumanShaders::EYELASHES;
	} else if (p_kind == "cloth") {
		code = MetaHumanShaders::CLOTH;
	} else if (p_kind.begins_with("hair_strands")) {
		// Blended brows, lashes and fuzz, or one of the scalp hair's variants (metahuman_shaders.h).
		if (p_kind == "hair_strands_opaque" || p_kind == "hair_strands_hashed") {
			code = "#define HAIR_SCALP\n";
			if (p_kind == "hair_strands_hashed") {
				code += "#define HAIR_HASHED\n";
			}
		}
		code += String(MetaHumanShaders::HAIR_STRANDS).replace("//HAIR_BSDF", _hair_bsdf());
		code = "shader_type spatial;\n" + code;
		if (p_kind == "hair_strands_fuzz") {
			// The skin's diffuse model. The strands' own wraps light round to the side turned from it, where the skin
			// is dark: pale specks on a face lit from the side (task 1120).
			const String wrapped = "diffuse_lambert_wrap";
			ERR_FAIL_COND_V_MSG(!code.contains(wrapped), Ref<Shader>(), "MetaHuman: HAIR_STRANDS no longer has the diffuse mode fuzz replaces.");
			code = code.replace(wrapped, "diffuse_burley");
		}
		// Fuzz is lit as the skin under it, so hair darkens it as it does that skin: else it sparkles there.
		if (p_kind == "hair_strands_fuzz" && bool(p_ctx.option("metahuman/hair/skin_occlusion", true))) {
			const String at_end = "\tSPECULAR = specular;\n";
			ERR_FAIL_COND_V_MSG(!code.contains(at_end), Ref<Shader>(), "MetaHuman: HAIR_STRANDS no longer has the place the hair occlusion goes.");
			// Counted from 2 mm in, about where the skin under the strand is: fuzz stands off it.
			const String occlusion = String(MetaHumanShaders::SKIN_HAIR_OCCLUSION_FRAGMENT)
											 .replace("(NORMAL + TANGENT * bend.x + BINORMAL * bend.y)", "NORMAL")
											 .replace("//HAIR_GRID_FRAGMENT", String(MetaHumanShaders::HAIR_GRID_FRAGMENT) + "\t\tgrid_point -= normalize(view_to_grid * NORMAL) * 0.002;\n");
			// And it fades out where the hair hides the skin: a strand left lit over skin gone dark is a speck. Only
			// where that skin faces the camera: at the face's outline there is no skin behind the strand to speck, the
			// hair counted along the normal hangs beside the face, and the light that reaches there is what the fuzz
			// is for (the scene's shadow maps still take it where hair is in the way, task 1120).
			const String after_alpha = "* (1.0 - 0.6 * smoothstep(0.7, 1.0, v_t));\n";
			ERR_FAIL_COND_V_MSG(!code.contains(after_alpha), Ref<Shader>(), "MetaHuman: HAIR_STRANDS no longer has the place the fuzz's fade goes.");
			code = code.replace(after_alpha, after_alpha + "\tALPHA *= mix(1.0, smoothstep(0.98, 1.0, AO / max(root_light, 1e-4)), smoothstep(0.05, 0.2, dot(NORMAL, VIEW)));\n");
			code = code.replace(at_end, at_end + occlusion);
			code = code.insert(code.find("void fragment() {"), String(MetaHumanShaders::HAIR_GRID) + MetaHumanShaders::SKIN_HAIR_OCCLUSION_UNIFORMS);
		}
	} else if (p_kind == "hair_shell" || p_kind == "hair_shell_cast") {
		code = "shader_type spatial;\n" + String(MetaHumanShaders::HAIR_SHELL).replace("//HAIR_BSDF", _hair_bsdf());
		if (p_kind == "hair_shell_cast") {
			// One mesh for the shell and its shadow (scalp_ribbons = None): the mesh is the shadow's, and is drawn in
			// the rest of the way to the shell's outline for the camera only.
			const String offset = "VERTEX += simulated_offset(CUSTOM0);\n";
			ERR_FAIL_COND_V_MSG(!code.contains(offset), Ref<Shader>(), "MetaHuman: HAIR_SHELL no longer has the place its inset goes.");
			code = code.replace(offset, offset + "\tif (!IN_SHADOW_PASS) {\n\t\tVERTEX -= NORMAL * " + String::num(SHELL_INSET - SHADOW_SHELL_INSET) + ";\n\t}\n");
		}
	}
	// The hair model's shaders (the scalp's strands and the shell) march the groom's density grid towards each light.
	if (code.contains("float hair_count_towards_light") && bool(p_ctx.option("metahuman/hair/density_shadow", true)) &&
			(p_kind.begins_with("hair_shell") || code.contains("#define HAIR_SCALP"))) {
		code = code.replace("//HAIR_GRID_FRAGMENT", MetaHumanShaders::HAIR_GRID_FRAGMENT).replace("//HAIR_GRID\n", MetaHumanShaders::HAIR_GRID);
		code = code.replace_first("shader_type spatial;\n", "shader_type spatial;\n#define HAIR_DENSITY_SHADOW\n");
		file += "_grid";
	}
	Ref<Shader> shader;
	if (!code.is_empty()) {
		shader = metahuman_shared_shader(SHARED_SHADER_FOLDER, file, code);
	}
	p_ctx.shaders.insert(p_kind, shader);
	return shader;
}

Color _color(const Variant &p_value, const Color &p_default) {
	const Array a = p_value;
	if (a.size() < 3) {
		return p_default;
	}
	return Color(a[0], a[1], a[2]);
}

// The texture the manifest gives a material for a role, by its color space.
void _bind_texture(Context &p_ctx, const Ref<ShaderMaterial> &p_material, const Dictionary &p_def, const String &p_role, const StringName &p_uniform, TextureKind p_kind) {
	const Array textures = p_def.get("textures", Array());
	for (int i = 0; i < textures.size(); i++) {
		const Dictionary texture = textures[i];
		if (String(texture.get("role", "")) == p_role) {
			const Ref<Texture2D> loaded = _texture(p_ctx, texture.get("path", ""), p_kind);
			if (loaded.is_valid()) {
				p_material->set_shader_parameter(p_uniform, loaded);
			}
			return;
		}
	}
}

// Unreal's ten wrinkle region masks, in the order of its T_head_wm_msk_Array (the slices SKIN_WRINKLE_FRAGMENT
// reads). misc/export_wrinkle_masks.py writes them out of an Unreal install.
const char *const WRINKLE_MASKS[] = {
	"T_head_wm1_msk_01",
	"T_head_wm1_msk_02",
	"T_head_wm1_msk_03",
	"T_head_wm1_msk_04a",
	"T_head_wm2_msk_01",
	"T_head_wm2_msk_02",
	"T_head_wm2_msk_03a",
	"T_head_wm3_msk_01",
	"T_head_wm3_msk_02",
	"T_head_wm13_msk_01",
};
// The masks are soft blobs: this is plenty, and the atlas is stored in the scene.
constexpr int WRINKLE_MASK_SIZE = 512;

Ref<Texture2D> _wrinkle_masks(Context &p_ctx) {
	if (p_ctx.wrinkle_masks_loaded) {
		return p_ctx.wrinkle_masks;
	}
	p_ctx.wrinkle_masks_loaded = true;

	const String folder = p_ctx.option("metahuman/materials/wrinkle_masks", String());
	if (folder.is_empty()) {
		return Ref<Texture2D>();
	}
	Vector<Ref<Image>> slices;
	for (const char *name : WRINKLE_MASKS) {
		const String path = folder.path_join(String(name) + ".png");
		if (!FileAccess::exists(path)) {
			break;
		}
		// Read as a file: they need not be imported textures.
		Ref<Image> image = memnew(Image);
		if (image->load_png_from_buffer(FileAccess::get_file_as_bytes(path)) != OK) {
			break;
		}
		image->convert(Image::FORMAT_RGBA8);
		image->resize(WRINKLE_MASK_SIZE, WRINKLE_MASK_SIZE, Image::INTERPOLATE_BILINEAR);
		slices.push_back(image);
	}
	if (slices.size() != (int)std::size(WRINKLE_MASKS)) {
		if (slices.is_empty() && !DirAccess::dir_exists_absolute(folder)) {
			print_line(vformat("MetaHuman: no wrinkle region masks in '%s', so the face gets no wrinkle or blood flow maps (see the MetaHuman guide).", folder));
		} else {
			WARN_PRINT(vformat("MetaHuman: '%s' lacks some of the ten wrinkle region masks (from %s.png); the face gets no wrinkle maps.", folder, WRINKLE_MASKS[slices.size()]));
		}
		return Ref<Texture2D>();
	}
	// Four tiles by three, as SKIN_WRINKLE_FRAGMENT reads them.
	Ref<Image> atlas = Image::create_empty(WRINKLE_MASK_SIZE * 4, WRINKLE_MASK_SIZE * 3, false, Image::FORMAT_RGBA8);
	for (int i = 0; i < slices.size(); i++) {
		atlas->blit_rect(slices[i], Rect2i(0, 0, WRINKLE_MASK_SIZE, WRINKLE_MASK_SIZE), Point2i(i % 4, i / 4) * WRINKLE_MASK_SIZE);
	}
	atlas->generate_mipmaps();
	p_ctx.wrinkle_masks = ImageTexture::create_from_image(atlas);
	return p_ctx.wrinkle_masks;
}

// A copy of the face's skin material that also draws the wrinkle and blood flow maps, or null if the export
// has none or the region masks are missing.
// Unreal's pore mask and pore normal maps, from the same folder as the wrinkle masks (misc/export_wrinkle_masks.py
// writes both). The mask first, then the normal maps in the order neutral, vertical, nose, horizontal.
const char *const PORE_MAPS[] = {
	"T_Pores_PoreMask",
	"T_Pores_Neutral_Normal3C",
	"T_Pores_Vertical_Normal3C",
	"T_Pores_Nose_Normal3C",
	"T_Pores_Horizontal_Normal3C",
};
constexpr int PORE_MAP_SIZE = 512;
// Repeats of the neutral pore map per UV unit of a MetaHuman head, at the default `skin_detail_size`: Unreal's
// Scalable Normals material tiles its coordinates 15 times, and every region's scale is 1.5.
constexpr float PORE_TILING = 22.5f;

const Vector<Ref<Texture2D>> &_pore_maps(Context &p_ctx) {
	if (p_ctx.pore_maps_loaded) {
		return p_ctx.pore_maps;
	}
	p_ctx.pore_maps_loaded = true;

	const String folder = p_ctx.option("metahuman/materials/wrinkle_masks", String());
	if (!p_ctx.option("metahuman/materials/region_pores", true) || folder.is_empty() || !DirAccess::dir_exists_absolute(folder)) {
		return p_ctx.pore_maps;
	}
	Vector<Ref<Texture2D>> maps;
	for (const char *name : PORE_MAPS) {
		const String path = folder.path_join(String(name) + ".png");
		Ref<Image> image = memnew(Image);
		if (!FileAccess::exists(path) || image->load_png_from_buffer(FileAccess::get_file_as_bytes(path)) != OK) {
			print_line(vformat("MetaHuman: '%s' has no %s.png, so the face gets one pore map all over. Run misc/export_wrinkle_masks.py again for the region pores.", folder, name));
			return p_ctx.pore_maps;
		}
		image->convert(Image::FORMAT_RGBA8);
		image->resize(PORE_MAP_SIZE, PORE_MAP_SIZE, Image::INTERPOLATE_BILINEAR);
		if (!maps.is_empty()) {
			// A normal map: keep x and y, and turn Unreal's green-down y into Godot's.
			PackedByteArray data = image->get_data();
			uint8_t *bytes = data.ptrw();
			for (int i = 0; i < data.size(); i += 4) {
				bytes[i + 1] = 255 - bytes[i + 1];
			}
			image->set_data(PORE_MAP_SIZE, PORE_MAP_SIZE, false, Image::FORMAT_RGBA8, data);
			image->convert(Image::FORMAT_RG8);
		}
		image->generate_mipmaps();
		maps.push_back(ImageTexture::create_from_image(image));
	}
	p_ctx.pore_maps = maps;
	return p_ctx.pore_maps;
}

// Turns a head's skin material into the region pore one, if the maps are there.
void _apply_region_pores(Context &p_ctx, const Ref<ShaderMaterial> &p_material) {
	const Vector<Ref<Texture2D>> &maps = _pore_maps(p_ctx);
	if (maps.is_empty()) {
		return;
	}
	p_material->set_shader(_shader(p_ctx, "skin_pores"));
	p_material->set_shader_parameter("pore_type_mask", maps[0]);
	p_material->set_shader_parameter("detail_normal_map", maps[1]);
	p_material->set_shader_parameter("pore_vertical_map", maps[2]);
	p_material->set_shader_parameter("pore_nose_map", maps[3]);
	p_material->set_shader_parameter("pore_horizontal_map", maps[4]);
}

Ref<ShaderMaterial> _wrinkle_material(Context &p_ctx, const Ref<Material> &p_material, const Dictionary &p_def) {
	Ref<ShaderMaterial> source = p_material;
	if (source.is_null()) {
		return Ref<ShaderMaterial>();
	}
	static const char *ROLES[][2] = {
		{ "normal_animated_wm1", "wrinkle_normal_1" },
		{ "normal_animated_wm2", "wrinkle_normal_2" },
		{ "normal_animated_wm3", "wrinkle_normal_3" },
		{ "base_color_animated_cm1", "wrinkle_color_1" },
		{ "base_color_animated_cm2", "wrinkle_color_2" },
		{ "base_color_animated_cm3", "wrinkle_color_3" },
	};
	int found = 0;
	const Array textures = p_def.get("textures", Array());
	for (int i = 0; i < textures.size(); i++) {
		const Dictionary texture = textures[i];
		for (const auto &role : ROLES) {
			if (String(texture.get("role", "")) == role[0]) {
				found++;
			}
		}
	}
	if (found != (int)std::size(ROLES)) {
		return Ref<ShaderMaterial>();
	}
	const Ref<Texture2D> masks = _wrinkle_masks(p_ctx);
	if (masks.is_null()) {
		return Ref<ShaderMaterial>();
	}
	Ref<ShaderMaterial> material = source->duplicate();
	const bool region_pores = source->get_shader_parameter("pore_type_mask").get_type() != Variant::NIL;
	material->set_shader(_shader(p_ctx, region_pores ? "skin_wrinkles_pores" : "skin_wrinkles"));
	for (const auto &role : ROLES) {
		// Data, also the colour ones: they are deltas around grey, under either name an export gives them
		// (`*_WM1.png` up to Poly Hammer 0.2.1, `*_WM1_Delta.png` from 0.4.0, beside full maps the manifest
		// does not name). Measured against 0.4.0's full maps: normals are 0.5 x (map - neutral) + 127.5, colors
		// 2 x (map - neutral) + 127.5, which SKIN_WRINKLE_FRAGMENT's x4 and x0.5 undo (task 1143).
		_bind_texture(p_ctx, material, p_def, role[0], role[1], TEXTURE_DELTA);
	}
	material->set_shader_parameter("wrinkle_masks", masks);
	return material;
}

// True for the slots Unreal hides (`M_Hide`): saliva and the ear cartilage.
bool _is_hidden_material(const Dictionary &p_def) {
	return String(p_def.get("display_name", "")) == "M_Hide";
}

Ref<Material> _material(Context &p_ctx, const String &p_id, const String &p_fallback_name) {
	if (const Ref<Material> *existing = p_ctx.materials.getptr(p_id)) {
		return *existing;
	}
	const Dictionary def = p_ctx.material_defs.has(p_id) ? p_ctx.material_defs[p_id] : Dictionary();
	const String type = def.get("type", "");
	const String name = def.get("display_name", p_fallback_name);

	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_name(name);
	if (type == "head" || type == "body") {
		material->set_shader(_shader(p_ctx, "skin"));
		_bind_texture(p_ctx, material, def, "base_color", "base_color_map", TEXTURE_COLOR);
		_bind_texture(p_ctx, material, def, "normal", "normal_map", TEXTURE_NORMAL);
		_bind_texture(p_ctx, material, def, "srmf", "srmf_map", TEXTURE_DATA);
		_bind_texture(p_ctx, material, def, "scatter", "scatter_map", TEXTURE_DATA);
		_bind_texture(p_ctx, material, def, "detail_normal", "detail_normal_map", TEXTURE_NORMAL);
		if (type == "head") {
			_apply_region_pores(p_ctx, material);
		}
	} else if (type == "eye_ball") {
		material->set_shader(_shader(p_ctx, "eye"));
		_bind_texture(p_ctx, material, def, "sclera_base_color", "sclera_color_map", TEXTURE_COLOR);
		_bind_texture(p_ctx, material, def, "iris_base_color", "iris_color_map", TEXTURE_COLOR);
		_bind_texture(p_ctx, material, def, "sclera_normal", "sclera_normal_map", TEXTURE_NORMAL);
		_bind_texture(p_ctx, material, def, "iris_normal", "iris_normal_map", TEXTURE_NORMAL);
		_bind_texture(p_ctx, material, def, "veins", "veins_map", TEXTURE_COLOR);
	} else if (type == "eye_shell") {
		material->set_shader(_shader(p_ctx, "eye_occlusion"));
	} else if (type == "eye_edge") {
		material->set_shader(_shader(p_ctx, "wet"));
	} else if (type == "teeth") {
		material->set_shader(_shader(p_ctx, "teeth"));
		_bind_texture(p_ctx, material, def, "base_color", "base_color_map", TEXTURE_COLOR);
		_bind_texture(p_ctx, material, def, "normal", "normal_map", TEXTURE_NORMAL);
		_bind_texture(p_ctx, material, def, "teeth_mask_001", "mouth_mask_map", TEXTURE_DATA);
		_bind_texture(p_ctx, material, def, "teeth_mask_002", "mouth_depth_map", TEXTURE_DATA);
	} else if (type == "eyelashes") {
		material->set_shader(_shader(p_ctx, "eyelashes"));
	} else if (type == "clothes") {
		material->set_shader(_shader(p_ctx, "cloth"));
		_bind_texture(p_ctx, material, def, "ambient_occlusion", "ambient_occlusion_map", TEXTURE_DATA);
		_bind_texture(p_ctx, material, def, "stitch_mask", "stitch_mask_map", TEXTURE_DATA);
		_bind_texture(p_ctx, material, def, "normal", "normal_map", TEXTURE_NORMAL);
		_bind_texture(p_ctx, material, def, "micro_normal", "micro_normal_map", TEXTURE_NORMAL);
		const Dictionary fabric = def.get("fabric", Dictionary());
		_bind_texture(p_ctx, material, def, "micro_height", "micro_height_map", TEXTURE_DATA);
		_bind_texture(p_ctx, material, def, "macro_variation", "heather_map", TEXTURE_DATA);
		if (material->get_shader_parameter("heather_map").get_type() != Variant::NIL) {
			// Unreal's default shirt shows 93 % plain color over it (detailColor_txOverlay).
			material->set_shader_parameter("heather_strength", 0.07);
		}
		// The manifest's colors are linear; source_color uniforms take sRGB.
		const Color grey(0.59, 0.59, 0.59);
		material->set_shader_parameter("fabric_color", _color(fabric.get("color", Variant()), grey).linear_to_srgb());
		material->set_shader_parameter("stitch_color", _color(fabric.get("stitch_color", Variant()), grey).linear_to_srgb());
		material->set_shader_parameter("micro_scale", fabric.get("micro_scale", 80.0));
		material->set_shader_parameter("normal_strength", fabric.get("normal_strength", 1.0));
		material->set_shader_parameter("micro_normal_strength", fabric.get("micro_normal_strength", 1.0));
	}

	Ref<Material> result = material;
	if (material->get_shader().is_null()) {
		// No manifest, or a slot this importer has no shader for yet.
		Ref<StandardMaterial3D> standard;
		standard.instantiate();
		standard->set_name(name);
		result = standard;
	}
	p_ctx.materials.insert(p_id, result);
	return result;
}

// Meshes -----------------------------------------------------------------------------------------

// The manifest's view of one DNA mesh: its material and the triangles left visible by clothing.
struct MeshInfo {
	String material_id;
	String material_type;
	bool hidden = false;
	Array visible_triangles; // [face, p0, p1, p2] in position indices.
};

void _generate_tangents(Array &r_arrays) {
	// SurfaceTool resets the skin weight count when created from arrays, so it only sees the
	// attributes tangents depend on. It keeps vertex order when given indices.
	Array basic;
	basic.resize(Mesh::ARRAY_MAX);
	basic[Mesh::ARRAY_VERTEX] = r_arrays[Mesh::ARRAY_VERTEX];
	basic[Mesh::ARRAY_NORMAL] = r_arrays[Mesh::ARRAY_NORMAL];
	basic[Mesh::ARRAY_TEX_UV] = r_arrays[Mesh::ARRAY_TEX_UV];
	basic[Mesh::ARRAY_INDEX] = r_arrays[Mesh::ARRAY_INDEX];
	Ref<SurfaceTool> st;
	st.instantiate();
	st->create_from_arrays(basic);
	st->generate_tangents();
	const Array result = st->commit_to_arrays();
	const PackedFloat32Array tangents = result[Mesh::ARRAY_TANGENT];
	const PackedVector3Array vertices = r_arrays[Mesh::ARRAY_VERTEX];
	if (tangents.size() == vertices.size() * 4) {
		r_arrays[Mesh::ARRAY_TANGENT] = tangents;
	} else {
		WARN_PRINT("MetaHuman: tangent generation changed the vertex count; normal maps will be wrong on this mesh.");
	}
}

struct Influence {
	int bone;
	float weight;
};

struct InfluenceStronger {
	bool operator()(const Influence &p_a, const Influence &p_b) const { return p_a.weight > p_b.weight; }
};

// The skin matrix of every bone with each face control alone at 1, as MetaHumanRig would pose it.
Vector<Vector<Transform3D>> _face_poses(const Context &p_ctx, const LoadedDNA &p_dna, int p_lod) {
	const Ref<MetaHumanDNA> &dna = p_dna.runtime;
	const PackedStringArray raw_names = dna->get_raw_control_names();
	Skeleton3D *skeleton = p_ctx.skeleton;
	const Vector<MetaHumanDNA::Joint> &joints = dna->get_joints();
	const rl4::ConstArrayView<uint16_t> attributes = dna->get_riglogic()->getJointVariableAttributeIndices(p_lod);
	rl4::RigInstance *rig = rl4::RigInstance::create(dna->get_riglogic());
	rig->setLOD(p_lod);
	LocalVector<Transform3D> local;
	local.resize(skeleton->get_bone_count());
	LocalVector<Transform3D> globals;
	globals.resize(local.size());
	Vector<Vector<Transform3D>> poses;
	for (int control = 0; control < raw_names.size(); control++) {
		if (!raw_names[control].begins_with("CTRL_expressions.")) {
			continue;
		}
		rl4::ArrayView<float> raw = rig->getRawControlValues();
		for (int i = 0; i < raw_names.size() && i < (int)raw.size(); i++) {
			// The correctives' driver joints stay at rest: the identity quaternion.
			raw[i] = raw_names[i].ends_with(".qw") ? 1.0f : 0.0f;
		}
		raw[control] = 1.0f;
		dna->get_riglogic()->calculate(rig);

		for (uint32_t i = 0; i < local.size(); i++) {
			local[i] = skeleton->get_bone_rest(i);
		}
		const rl4::ConstArrayView<float> deltas = rig->getJointOutputs();
		for (const uint16_t attribute : attributes) {
			const int joint = attribute / MetaHumanRigLogic::JOINT_ATTRIBUTE_COUNT;
			if (joint >= joints.size()) {
				continue;
			}
			const float *d = deltas.data() + joint * MetaHumanRigLogic::JOINT_ATTRIBUTE_COUNT;
			const MetaHumanDNA::Joint &neutral = joints[joint];
			const Quaternion rotation = (neutral.rotation * Quaternion(d[3], d[4], d[5], d[6])).normalized();
			const Basis basis = Basis(rotation).scaled_local(neutral.scale + Vector3(d[7], d[8], d[9]));
			const Vector3 position = neutral.translation + Vector3(d[0], d[1], d[2]) * MetaHumanDNA::DNA_TO_GODOT_SCALE;
			local[p_dna.joint_bones[joint]] = Transform3D(basis, position);
		}
		Vector<Transform3D> pose;
		pose.resize(local.size());
		for (uint32_t i = 0; i < local.size(); i++) {
			// Bones are added parent first.
			const int parent = skeleton->get_bone_parent(i);
			globals[i] = parent >= 0 ? globals[parent] * local[i] : local[i];
			pose.write[i] = globals[i] * p_ctx.global_rests[i].affine_inverse();
		}
		poses.push_back(pose);
	}
	rl4::RigInstance::destroy(rig);
	return poses;
}

// Builds one DNA mesh as an 8-weight skinned surface. Returns false when it has no triangles left.
bool _build_dna_surface(Context &p_ctx, const LoadedDNA &p_dna, uint16_t p_mesh, const MeshInfo &p_info, const Vector<Vector<Transform3D>> &p_fit_poses, Array &r_arrays) {
	const dna::BinaryStreamReader *r = p_dna.reader.get();

	const rl4::ConstArrayView<float> px = r->getVertexPositionXs(p_mesh);
	const rl4::ConstArrayView<float> py = r->getVertexPositionYs(p_mesh);
	const rl4::ConstArrayView<float> pz = r->getVertexPositionZs(p_mesh);
	const rl4::ConstArrayView<float> nx = r->getVertexNormalXs(p_mesh);
	const rl4::ConstArrayView<float> ny = r->getVertexNormalYs(p_mesh);
	const rl4::ConstArrayView<float> nz = r->getVertexNormalZs(p_mesh);
	const rl4::ConstArrayView<float> tu = r->getVertexTextureCoordinateUs(p_mesh);
	const rl4::ConstArrayView<float> tv = r->getVertexTextureCoordinateVs(p_mesh);
	const rl4::ConstArrayView<uint32_t> layout_positions = r->getVertexLayoutPositionIndices(p_mesh);
	const rl4::ConstArrayView<uint32_t> layout_uvs = r->getVertexLayoutTextureCoordinateIndices(p_mesh);
	const rl4::ConstArrayView<uint32_t> layout_normals = r->getVertexLayoutNormalIndices(p_mesh);
	const uint32_t face_count = r->getFaceCount(p_mesh);

	// Triangles in DNA layout indices, wound clockwise (Godot's front face; DNA faces are CCW).
	LocalVector<uint32_t> triangles;
	const bool use_visibility = !p_info.visible_triangles.is_empty() && p_ctx.option("metahuman/hide_skin_under_clothing", true);
	if (use_visibility) {
		triangles.reserve(p_info.visible_triangles.size() * 3);
		for (int i = 0; i < p_info.visible_triangles.size(); i++) {
			const Array entry = p_info.visible_triangles[i];
			if (entry.size() < 4) {
				continue;
			}
			const uint32_t face = (int64_t)entry[0];
			ERR_CONTINUE(face >= face_count);
			const rl4::ConstArrayView<uint32_t> face_layouts = r->getFaceVertexLayoutIndices(p_mesh, face);
			uint32_t tri[3];
			bool found = true;
			for (int k = 0; k < 3 && found; k++) {
				const uint32_t position = (int64_t)entry[k + 1];
				found = false;
				for (uint32_t layout : face_layouts) {
					if (layout_positions[layout] == position) {
						tri[k] = layout;
						found = true;
						break;
					}
				}
			}
			if (found) {
				triangles.push_back(tri[0]);
				triangles.push_back(tri[2]);
				triangles.push_back(tri[1]);
			}
		}
	} else {
		for (uint32_t f = 0; f < face_count; f++) {
			const rl4::ConstArrayView<uint32_t> face_layouts = r->getFaceVertexLayoutIndices(p_mesh, f);
			for (uint32_t k = 1; k + 1 < face_layouts.size(); k++) {
				triangles.push_back(face_layouts[0]);
				triangles.push_back(face_layouts[k + 1]);
				triangles.push_back(face_layouts[k]);
			}
		}
	}
	if (triangles.is_empty()) {
		return false;
	}

	// Only the layouts the triangles use become vertices: hidden skin is then not skinned either.
	HashMap<uint32_t, int> vertex_of_layout;
	LocalVector<uint32_t> layouts;
	PackedInt32Array indices;
	indices.resize(triangles.size());
	for (uint32_t i = 0; i < triangles.size(); i++) {
		HashMap<uint32_t, int>::Iterator E = vertex_of_layout.find(triangles[i]);
		if (!E) {
			E = vertex_of_layout.insert(triangles[i], layouts.size());
			layouts.push_back(triangles[i]);
		}
		indices.write[i] = E->value;
	}

	const int vertex_count = layouts.size();
	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedVector2Array uvs;
	PackedInt32Array bones;
	PackedFloat32Array weights;
	vertices.resize(vertex_count);
	normals.resize(vertex_count);
	uvs.resize(vertex_count);
	bones.resize(vertex_count * 8);
	weights.resize(vertex_count * 8);

	LocalVector<Influence> influences;
	LocalVector<int> full_bones;
	LocalVector<float> full_weights;
	for (int v = 0; v < vertex_count; v++) {
		const uint32_t layout = layouts[v];
		const uint32_t p = layout_positions[layout];
		const uint32_t n = layout_normals[layout];
		const uint32_t t = layout_uvs[layout];
		vertices.write[v] = Vector3(px[p], py[p], pz[p]) * MetaHumanDNA::DNA_TO_GODOT_SCALE;
		normals.write[v] = Vector3(nx[n], ny[n], nz[n]).normalized();
		uvs.write[v] = Vector2(tu[t], 1.0 - tv[t]);

		// Godot skins with at most 8 influences (metahuman_weight_fit.h).
		const rl4::ConstArrayView<float> w = r->getSkinWeightsValues(p_mesh, p);
		const rl4::ConstArrayView<uint16_t> j = r->getSkinWeightsJointIndices(p_mesh, p);
		influences.clear();
		for (uint32_t k = 0; k < w.size() && k < j.size(); k++) {
			if (w[k] > 0.0f && j[k] < p_dna.joint_bones.size()) {
				influences.push_back({ p_dna.joint_bones[j[k]], w[k] });
			}
		}
		influences.sort_custom<InfluenceStronger>();
		float total = 0.0;
		for (const Influence &influence : influences) {
			total += influence.weight;
		}
		full_bones.resize(influences.size());
		full_weights.resize(influences.size());
		for (uint32_t k = 0; k < influences.size(); k++) {
			full_bones[k] = influences[k].bone;
			full_weights[k] = influences[k].weight / total;
		}
		int fitted_bones[8] = {};
		float fitted_weights[8] = {};
		metahuman_fit_weights(vertices[v], full_bones.ptr(), full_weights.ptr(), influences.size(), p_fit_poses, fitted_bones, fitted_weights);
		metahuman_quantize_weights(fitted_weights);
		for (int k = 0; k < 8; k++) {
			bones.write[v * 8 + k] = fitted_bones[k];
			weights.write[v * 8 + k] = fitted_weights[k];
		}
	}

	r_arrays.resize(Mesh::ARRAY_MAX);
	r_arrays[Mesh::ARRAY_VERTEX] = vertices;
	r_arrays[Mesh::ARRAY_NORMAL] = normals;
	r_arrays[Mesh::ARRAY_TEX_UV] = uvs;
	r_arrays[Mesh::ARRAY_BONES] = bones;
	r_arrays[Mesh::ARRAY_WEIGHTS] = weights;
	r_arrays[Mesh::ARRAY_INDEX] = indices;
	if (p_ctx.flags & EditorSceneFormatImporter::IMPORT_GENERATE_TANGENT_ARRAYS) {
		_generate_tangents(r_arrays);
	}
	return true;
}

HashMap<int, MeshInfo> _mesh_infos(Context &p_ctx, const String &p_role) {
	HashMap<int, MeshInfo> infos;
	const Array geometries = p_ctx.manifest.get("dna_geometry", Array());
	for (int g = 0; g < geometries.size(); g++) {
		const Dictionary geometry = geometries[g];
		if (String(geometry.get("role", "")) != p_role) {
			continue;
		}
		const Array meshes = geometry.get("meshes", Array());
		for (int i = 0; i < meshes.size(); i++) {
			const Dictionary mesh = meshes[i];
			const Dictionary material = mesh.get("material", Dictionary());
			MeshInfo info;
			info.material_id = material.get("name", "");
			info.material_type = material.get("type", "");
			const Dictionary def = p_ctx.material_defs.has(info.material_id) ? p_ctx.material_defs[info.material_id] : Dictionary();
			info.hidden = _is_hidden_material(def);
			infos.insert((int)mesh.get("mesh_index", -1), info);
		}
		// Visibility under clothing, from the geometry file.
		const String geometry_path = geometry.get("path", "");
		if (geometry_path.is_empty() || !p_ctx.option("metahuman/hide_skin_under_clothing", true)) {
			continue;
		}
		const Dictionary geometry_data = _load_json(p_ctx.folder.path_join(geometry_path));
		const Array geometry_meshes = geometry_data.get("meshes", Array());
		for (int i = 0; i < geometry_meshes.size(); i++) {
			const Dictionary mesh = geometry_meshes[i];
			MeshInfo *info = infos.getptr((int)mesh.get("mesh_index", -1));
			if (info && bool(mesh.get("visibility_valid", false))) {
				info->visible_triangles = mesh.get("visible_triangles", Array());
			}
		}
	}
	return infos;
}

// Scales the skin's tiling pore normal to the mesh. The map repeats in UV space, and the body's UVs
// cover ~3.4x more skin per unit than the face's (Ava: median 1.34 against 0.40 m per UV unit), so a
// fixed tiling gave the body pores 3.4x the face's size. One repeat covers
// `metahuman/materials/skin_detail_size` of skin (1.2 cm: the map's ~1,300 pore marks per repeat then
// land at ~900 per cm², the face's follicle density, and its detail sits below the ~1 mm the baked 8K
// normal resolves; webgpu_notes/work/results/25-metahuman-skin-coarse). The median per-triangle
// density is used, so the densely triangulated face, not the scalp or neck, sets the size.
// The detail also fades out at the end of LOD 0, as Unreal turns it off from face LOD 1.
void _fit_skin_detail(Context &p_ctx, const Ref<Material> &p_material, const Array &p_arrays, float p_lod0_end) {
	const Ref<ShaderMaterial> material = p_material;
	if (material.is_null()) {
		return;
	}
	const PackedVector3Array vertices = p_arrays[Mesh::ARRAY_VERTEX];
	const PackedVector2Array uvs = p_arrays[Mesh::ARRAY_TEX_UV];
	const PackedInt32Array indices = p_arrays[Mesh::ARRAY_INDEX];
	if (uvs.size() != vertices.size()) {
		return;
	}
	LocalVector<float> densities;
	densities.reserve(indices.size() / 3);
	for (int i = 0; i + 2 < indices.size(); i += 3) {
		const int a = indices[i], b = indices[i + 1], c = indices[i + 2];
		const float area = (vertices[b] - vertices[a]).cross(vertices[c] - vertices[a]).length();
		const float uv_area = Math::abs((uvs[b] - uvs[a]).cross(uvs[c] - uvs[a]));
		if (area > 0.0f && uv_area > 1e-12f) {
			densities.push_back(Math::sqrt(area / uv_area));
		}
	}
	if (densities.is_empty()) {
		return;
	}
	densities.sort();
	const float meters_per_uv = densities[densities.size() / 2];
	const float detail_size = MAX(0.001f, p_ctx.option("metahuman/materials/skin_detail_size", 0.012f));
	// The region pores keep Unreal's tiling of the head's UVs; `skin_detail_size` scales it all the same.
	const bool region_pores = material->get_shader_parameter("pore_type_mask").get_type() != Variant::NIL;
	material->set_shader_parameter("detail_normal_tiling", region_pores ? PORE_TILING * 0.012f / detail_size : meters_per_uv / detail_size);
	if (p_lod0_end > 0.0f) {
		material->set_shader_parameter("detail_fade_begin", p_lod0_end * 0.5f);
		material->set_shader_parameter("detail_fade_end", p_lod0_end);
	} else {
		// A single LOD: no switch to fade at.
		material->set_shader_parameter("detail_fade_begin", 1e5f);
		material->set_shader_parameter("detail_fade_end", 2e5f);
	}
}

// The head occluder's units per metre: the ray test takes a triangle under a few millimetres for parallel
// to every ray, so in metres the rays pass through the lids.
constexpr float OCCLUDER_SCALE = 1000.0f;

// The triangles of a surface for the rays of the bakes below, in millimetres.
Ref<TriangleMesh> _occluder(const Array &p_arrays) {
	const PackedVector3Array positions = p_arrays[Mesh::ARRAY_VERTEX];
	const PackedInt32Array indices = p_arrays[Mesh::ARRAY_INDEX];
	Vector<Vector3> faces;
	faces.resize(indices.size());
	for (int i = 0; i < indices.size(); i++) {
		faces.write[i] = positions[indices[i]] * OCCLUDER_SCALE;
	}
	Ref<TriangleMesh> occluder;
	occluder.instantiate();
	occluder->create(faces);
	return occluder;
}

// How much of the surroundings each vertex sees past the head, in COLOR.r: the eye and tear line shaders
// take their reflections down by it, or they mirror the whole sky through the lids and the socket. Rays
// over the hemisphere of the vertex normal, those from above counting for more, as a lid hides the sky.
// Baked at rest, so it turns with the eyeball; the gaze moves the lids' edge little across it.
void _bake_openness(const Ref<TriangleMesh> &p_occluder, Array &r_arrays) {
	const PackedVector3Array vertices = r_arrays[Mesh::ARRAY_VERTEX];
	const PackedVector3Array normals = r_arrays[Mesh::ARRAY_NORMAL];
	if (p_occluder.is_null() || normals.size() != vertices.size()) {
		return;
	}
	constexpr int DIRECTIONS = 192;
	Vector3 directions[DIRECTIONS];
	for (int i = 0; i < DIRECTIONS; i++) {
		// A Fibonacci sphere: even, and the same at every import.
		const real_t y = 1.0 - 2.0 * (i + 0.5) / DIRECTIONS;
		const real_t radius = Math::sqrt(1.0 - y * y);
		const real_t angle = i * 2.399963229728653;
		directions[i] = Vector3(Math::cos(angle) * radius, y, Math::sin(angle) * radius);
	}
	PackedColorArray colors;
	colors.resize(vertices.size());
	Color *out = colors.ptrw();
	for (int v = 0; v < vertices.size(); v++) {
		const Vector3 normal = normals[v].normalized();
		const Vector3 start = (vertices[v] + normal * 0.0002) * OCCLUDER_SCALE;
		real_t open = 0.0;
		real_t total = 0.0;
		for (const Vector3 &direction : directions) {
			const real_t facing = direction.dot(normal);
			if (facing <= 0.05) {
				continue;
			}
			const real_t weight = facing * (1.0 + 1.5 * MAX(direction.y, (real_t)0.0));
			total += weight;
			Vector3 point, hit_normal;
			if (!p_occluder->intersect_ray(start, direction, point, hit_normal)) {
				open += weight;
			}
		}
		const float openness = total > 0.0 ? open / total : 0.0;
		out[v] = Color(openness, openness, openness);
	}
	r_arrays[Mesh::ARRAY_COLOR] = colors;
}

// The eyeball's axis, out through the pupil, in each vertex's tangent space, in COLOR.gb: the eye shader bends
// its view ray and dishes its iris about it, and it turns with the eyeball. It is the mean normal about the
// middle of the UV, where the iris sits. Returns the UV units in a meter of eyeball there, or 0.
float _bake_eye_axis(Array &r_arrays) {
	const PackedVector3Array vertices = r_arrays[Mesh::ARRAY_VERTEX];
	const PackedVector3Array normals = r_arrays[Mesh::ARRAY_NORMAL];
	const PackedFloat32Array tangents = r_arrays[Mesh::ARRAY_TANGENT];
	const PackedVector2Array uvs = r_arrays[Mesh::ARRAY_TEX_UV];
	PackedColorArray colors = r_arrays[Mesh::ARRAY_COLOR];
	if (vertices.is_empty() || normals.size() != vertices.size() || uvs.size() != vertices.size() || tangents.size() != vertices.size() * 4 || colors.size() != vertices.size()) {
		return 0.0f;
	}
	const Vector2 middle(0.5, 0.5);
	int apex = 0;
	Vector3 axis;
	for (int v = 0; v < vertices.size(); v++) {
		if (uvs[v].distance_squared_to(middle) < uvs[apex].distance_squared_to(middle)) {
			apex = v;
		}
		if (uvs[v].distance_to(middle) < 0.08) {
			axis += normals[v].normalized();
		}
	}
	if (axis.is_zero_approx()) {
		axis = normals[apex];
	}
	axis.normalize();
	double uv_total = 0.0;
	double meter_total = 0.0;
	Color *out = colors.ptrw();
	for (int v = 0; v < vertices.size(); v++) {
		const Vector3 normal = normals[v].normalized();
		const Vector3 tangent(tangents[v * 4], tangents[v * 4 + 1], tangents[v * 4 + 2]);
		const Vector3 binormal = normal.cross(tangent) * tangents[v * 4 + 3];
		out[v].g = 0.5 + 0.5 * axis.dot(tangent);
		out[v].b = 0.5 + 0.5 * axis.dot(binormal);
		// Over the iris, not the pole itself, where the UV distance is noise.
		const float uv_distance = uvs[v].distance_to(middle);
		if (uv_distance > 0.05 && uv_distance < 0.15) {
			const Vector3 from_apex = vertices[v] - vertices[apex];
			uv_total += uvs[v].distance_to(uvs[apex]);
			meter_total += (from_apex - axis * from_apex.dot(axis)).length();
		}
	}
	r_arrays[Mesh::ARRAY_COLOR] = colors;
	return meter_total > 0.0 ? float(uv_total / meter_total) : 0.0f;
}

// The skin's ambient occlusion and bent normal, as Unreal's head material takes from
// T_MH_BentNormal_AO, but cast from this head's own shape. COLOR.r is the share of the sky a vertex sees past
// the head (cosine-weighted), COLOR.gb the tangent space XY of the mean direction it sees it in, and COLOR.a is
// 0 to say so: a mesh without vertex colors reads as white, which the shader takes for no bend.
// Within `LID_REACH` of an eye joint the occlusion stops at `LID_FLOOR`: the lids fold under themselves with
// the eyes open, and a blink brings the folds out, which would be dark bands. Unreal's map is that light there.
constexpr float LID_REACH = 0.017f;
constexpr float LID_FADE = 0.004f;
constexpr float LID_FLOOR = 0.5f;

struct SkinOcclusionBake {
	static constexpr int RAYS = 128;

	const TriangleMesh *occluder = nullptr;
	const Vector3 *vertices = nullptr;
	const Vector3 *normals = nullptr;
	const float *tangents = nullptr;
	const Vector<Vector3> *eyes = nullptr;
	Color *out = nullptr;
	Vector3 rays[RAYS];

	void bake_vertex(uint32_t p_vertex, void *) {
		const Vector3 normal = normals[p_vertex].normalized();
		const Vector3 tangent = Vector3(tangents[p_vertex * 4], tangents[p_vertex * 4 + 1], tangents[p_vertex * 4 + 2]).normalized();
		// The binormal the renderer builds from the same two.
		const Vector3 binormal = normal.cross(tangent) * tangents[p_vertex * 4 + 3];
		const Vector3 side = Math::abs(normal.x) < 0.9 ? Vector3(1, 0, 0) : Vector3(0, 1, 0);
		const Vector3 axis_x = side.cross(normal).normalized();
		const Vector3 axis_y = normal.cross(axis_x);
		const Vector3 start = (vertices[p_vertex] + normal * 0.0002) * OCCLUDER_SCALE;
		int open = 0;
		Vector3 seen;
		for (const Vector3 &ray : rays) {
			const Vector3 direction = axis_x * ray.x + axis_y * ray.y + normal * ray.z;
			Vector3 point, hit_normal;
			if (!occluder->intersect_ray(start, direction, point, hit_normal)) {
				open++;
				seen += direction;
			}
		}
		const Vector3 bent = open > 0 ? seen.normalized() : normal;
		float occlusion = float(open) / RAYS;
		for (const Vector3 &eye : *eyes) {
			const float reach = CLAMP((LID_REACH + LID_FADE - float(vertices[p_vertex].distance_to(eye))) / LID_FADE, 0.0f, 1.0f);
			occlusion = MAX(occlusion, LID_FLOOR * reach);
		}
		out[p_vertex] = Color(occlusion, 0.5f + 0.5f * float(bent.dot(tangent)), 0.5f + 0.5f * float(bent.dot(binormal)), 0.0f);
	}
};

void _bake_skin_occlusion(const Ref<TriangleMesh> &p_occluder, const Vector<Vector3> &p_eyes, Array &r_arrays) {
	const PackedVector3Array vertices = r_arrays[Mesh::ARRAY_VERTEX];
	const PackedVector3Array normals = r_arrays[Mesh::ARRAY_NORMAL];
	const PackedFloat32Array tangents = r_arrays[Mesh::ARRAY_TANGENT];
	if (p_occluder.is_null() || normals.size() != vertices.size() || tangents.size() != vertices.size() * 4) {
		return;
	}
	PackedColorArray colors;
	colors.resize(vertices.size());
	SkinOcclusionBake bake;
	bake.occluder = p_occluder.ptr();
	bake.vertices = vertices.ptr();
	bake.normals = normals.ptr();
	bake.tangents = tangents.ptr();
	bake.eyes = &p_eyes;
	bake.out = colors.ptrw();
	// Cosine-weighted over the hemisphere around +Z, from a Fibonacci spiral: even, and the same at every import.
	for (int i = 0; i < SkinOcclusionBake::RAYS; i++) {
		const real_t u = (i + 0.5) / SkinOcclusionBake::RAYS;
		const real_t radius = Math::sqrt(u);
		const real_t angle = i * 2.399963229728653;
		bake.rays[i] = Vector3(Math::cos(angle) * radius, Math::sin(angle) * radius, Math::sqrt(1.0 - u));
	}
	WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_template_group_task(&bake, &SkinOcclusionBake::bake_vertex, (void *)nullptr, vertices.size(), -1, true, "MetaHumanSkinOcclusion");
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);
	r_arrays[Mesh::ARRAY_COLOR] = colors;
}

// The shade of the lips and cheeks on the teeth, gums and tongue, in COLOR.r: darker towards the mouth
// corners, and away from where the teeth meet, under the lips. Teeth mask 002 has the depth into the
// mouth; no shadow map resolves either at this size.
void _bake_mouth_shade(Array &r_arrays) {
	const PackedVector3Array vertices = r_arrays[Mesh::ARRAY_VERTEX];
	if (vertices.is_empty()) {
		return;
	}
	AABB bounds(vertices[0], Vector3());
	for (const Vector3 &v : vertices) {
		bounds.expand_to(v);
	}
	const Vector3 center = bounds.get_center();
	PackedColorArray colors;
	colors.resize(vertices.size());
	Color *out = colors.ptrw();
	for (int i = 0; i < vertices.size(); i++) {
		const float under_lip = 1.0f - 0.45f * Math::smoothstep(0.004f, 0.012f, (float)Math::abs(vertices[i].y - center.y));
		const float corner = 1.0f - 0.6f * Math::smoothstep(0.006f, 0.026f, (float)Math::abs(vertices[i].x - center.x));
		const float shade = under_lip * corner;
		out[i] = Color(shade, shade, shade);
	}
	r_arrays[Mesh::ARRAY_COLOR] = colors;
}

void _add_dna_meshes(Context &p_ctx, const LoadedDNA &p_dna, const String &p_role, const float *p_default_distances, int p_default_distance_count, int p_max_lods) {
	const dna::BinaryStreamReader *r = p_dna.reader.get();
	const HashMap<int, MeshInfo> infos = _mesh_infos(p_ctx, p_role);
	const float distance_scale = p_ctx.option("metahuman/lods/distance_scale", 1.0f);
	const int lod_count = MIN((int)r->getLODCount(), p_max_lods);

	for (int lod = 0; lod < lod_count; lod++) {
		const float begin = lod > 0 ? p_default_distances[MIN(lod - 1, p_default_distance_count - 1)] * distance_scale : 0.0;
		const float end = lod + 1 < lod_count ? p_default_distances[MIN(lod, p_default_distance_count - 1)] * distance_scale : 0.0;
		for (uint16_t mesh_index : r->getMeshIndicesForLOD(lod)) {
			const String dna_name = _dna_string(r->getMeshName(mesh_index));
			MeshInfo info;
			if (const MeshInfo *found = infos.getptr(mesh_index)) {
				info = *found;
			}
			// The material comes from the mesh's name (`eyeLeft_lod3_mesh` -> `eyeLeft_shader_shader`).
			// The manifest's per-mesh material list cannot be trusted past LOD 2: it repeats LOD 0's
			// nine slots for every LOD, but saliva and cartilage are gone from LOD 3 on, so from there
			// it gives each mesh its neighbor's material (webgpu_notes/TASKS.md §2.33).
			const int lod_suffix = dna_name.find("_lod");
			const String slot = (lod_suffix > 0 ? dna_name.substr(0, lod_suffix) : dna_name) + "_shader_shader";
			if (const String *id = p_ctx.material_by_slot.getptr(slot)) {
				const Dictionary &def = p_ctx.material_defs[*id];
				info.material_id = *id;
				info.material_type = def.get("type", "");
				info.hidden = _is_hidden_material(def);
			}
			if (info.hidden || (info.material_type == "eyelashes" && p_ctx.groom_eyelashes)) {
				continue;
			}
			float eye_uv_per_meter = 0.0f;
			Array arrays;
			// The head's expressions are what losing influences spoils; its near LODs are what show it.
			const Vector<Vector<Transform3D>> fit_poses = info.material_type == "head" && lod < 2 ? _face_poses(p_ctx, p_dna, lod) : Vector<Vector<Transform3D>>();
			if (!_build_dna_surface(p_ctx, p_dna, mesh_index, info, fit_poses, arrays)) {
				continue;
			}
			if (dna_name == "head_lod0_mesh") {
				p_ctx.head_surface.set_from_arrays(arrays);
				p_ctx.head_arrays = arrays;
				p_ctx.head_occluder = _occluder(arrays);
				const PackedVector3Array head_vertices = arrays[Mesh::ARRAY_VERTEX];
				for (const Vector3 &v : head_vertices) {
					p_ctx.head_vertices.push_back(v);
				}
			}
			if (info.material_type == "head") {
				// Each LOD against its own surface: a coarser one dips under LOD 0's.
				Vector<Vector3> eyes;
				for (const char *joint : { "FACIAL_L_Eye", "FACIAL_R_Eye" }) {
					const int bone = p_ctx.skeleton->find_bone(joint);
					if (bone >= 0) {
						eyes.push_back(p_ctx.skeleton->get_bone_global_rest(bone).origin);
					}
				}
				_bake_skin_occlusion(dna_name == "head_lod0_mesh" ? p_ctx.head_occluder : _occluder(arrays), eyes, arrays);
			} else if (info.material_type == "eye_ball" || info.material_type == "eye_edge") {
				_bake_openness(p_ctx.head_occluder, arrays);
				if (info.material_type == "eye_ball") {
					eye_uv_per_meter = _bake_eye_axis(arrays);
				}
			} else if (info.material_type == "teeth") {
				_bake_mouth_shade(arrays);
			}
			const String material_id = info.material_id.is_empty() ? dna_name : info.material_id;
			Ref<Material> material = _material(p_ctx, material_id, dna_name.trim_suffix("_mesh"));
			if (lod == 0 && (info.material_type == "head" || info.material_type == "body")) {
				_fit_skin_detail(p_ctx, material, arrays, end);
			}
			const Ref<ShaderMaterial> eye_material = material;
			if (lod == 0 && eye_uv_per_meter > 0.0f && eye_material.is_valid()) {
				eye_material->set_shader_parameter("uv_per_meter", eye_uv_per_meter);
			}
			bool wrinkles = false;
			if (lod == 0 && info.material_type == "head" && p_ctx.material_defs.has(material_id)) {
				const Ref<ShaderMaterial> wrinkled = _wrinkle_material(p_ctx, material, p_ctx.material_defs[material_id]);
				if (wrinkled.is_valid()) {
					material = wrinkled;
					wrinkles = true;
				}
			}

			Ref<ImporterMesh> mesh;
			mesh.instantiate();
			// The DNA carries its own LODs, each with a matching rig LOD.
			mesh->set_meta("_authored_lods", true);
			mesh->set_name(dna_name.trim_suffix("_mesh"));
			// Past LOD 1 the lids are a few pixels.
			// The face moves by joint translation, and a skinned normal only turns with its bones: the head's are
			// recomputed after skinning, as Unreal does.
			const uint64_t recompute = info.material_type == "head" ? (uint64_t)Mesh::ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS : 0;
			mesh->add_surface(Mesh::PRIMITIVE_TRIANGLES, arrays, TypedArray<Array>(), Dictionary(), material, material.is_valid() ? material->get_name() : String(), Mesh::ARRAY_FLAG_USE_8_BONE_WEIGHTS | recompute);

			ImporterMeshInstance3D *instance = memnew(ImporterMeshInstance3D);
			instance->set_name(dna_name.trim_suffix("_mesh"));
			instance->set_mesh(mesh);
			instance->set_skin(p_ctx.skin);
			instance->set_skeleton_path(NodePath(".."));
			instance->set_visibility_range_begin(begin);
			instance->set_visibility_range_end(end);
			if (info.material_type == "eye_shell" || info.material_type == "eye_edge" || info.material_type == "eyelashes" || info.material_type == "teeth") {
				// Small, inside or transparent: their shadows cost a draw each for nothing visible.
				instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
			}
			if (wrinkles) {
				// Where MetaHumanRig writes the face's wrinkle weights.
				instance->set_meta("metahuman_wrinkles", true);
			}
			p_ctx.skeleton->add_child(instance, true);
			instance->set_owner(p_ctx.skeleton->get_owner());
		}
	}
}

// Grooms -----------------------------------------------------------------------------------------

enum ScalpMode {
	SCALP_NONE,
	SCALP_SHELL,
	// Decimated strands up close, the shell beyond metahuman/hair/scalp_strand_distance.
	SCALP_STRANDS,
};

// Which of the scalp strands' ribbon meshes are made, when the strand pass draws the hair.
enum ScalpRibbons {
	SCALP_RIBBONS_ALL,
	SCALP_RIBBONS_FAR,
	SCALP_RIBBONS_NONE,
};

enum ScalpCoverage {
	SCALP_COVERAGE_SOLID,
	SCALP_COVERAGE_HASHED,
};

enum StrandMode {
	STRANDS_NONE,
	STRANDS_ON,
};

enum EyelashMode {
	EYELASHES_DNA_CARDS,
	EYELASHES_STRANDS,
};

struct GroomSource {
	String path;
	MetaHumanHair::GroomKind kind = MetaHumanHair::GROOM_UNKNOWN;
	Dictionary material; // The manifest's material, with hair_color.
	Dictionary settings; // The component's groom settings (root_scale, tip_scale, ...).
	// From the manifest's groom_groups[].physics: whether Unreal simulates this groom at all, and how
	// far its strands keep from the body.
	bool simulate = true;
	float collision_radius = 0.0; // Meters.
	// The widest strand's width in the groom asset, meters; 0 when the manifest has none.
	float get_hair_width() const { return float(settings.get("width", 0.0)) * 0.01f; }
};

// The grooms of the export: from the manifest's alembic components, else Grooms/*.abc by file name.
Vector<GroomSource> _groom_sources(const Context &p_ctx) {
	Vector<GroomSource> sources;
	const Array components = p_ctx.manifest.get("components", Array());
	for (int i = 0; i < components.size(); i++) {
		const Dictionary component = components[i];
		if (String(component.get("type", "")) != "alembic") {
			continue;
		}
		GroomSource source;
		source.path = p_ctx.folder.path_join(String(component.get("path", "")));
		source.settings = component.get("groom", Dictionary());
		const Array groups = component.get("groom_groups", Array());
		bool any_physics = false;
		bool any_simulates = false;
		for (int g = 0; g < groups.size(); g++) {
			const Dictionary physics = Dictionary(groups[g]).get("physics", Dictionary());
			if (physics.has("simulate")) {
				any_physics = true;
				any_simulates = any_simulates || bool(physics["simulate"]);
			}
			source.collision_radius = MAX(source.collision_radius, float(physics.get("collision_radius", 0.0)) * 0.01f);
		}
		source.simulate = !any_physics || any_simulates;
		const Array materials = component.get("materials", Array());
		if (!materials.is_empty()) {
			const String id = Dictionary(materials[0]).get("name", "");
			if (p_ctx.material_defs.has(id)) {
				source.material = p_ctx.material_defs[id];
			}
		}
		source.kind = MetaHumanHair::groom_kind(component.get("name", ""), source.material.get("type", ""));
		sources.push_back(source);
	}
	if (sources.is_empty()) {
		const String dir = p_ctx.folder.path_join("Grooms");
		PackedStringArray files = DirAccess::get_files_at(dir);
		files.sort();
		for (const String &file : files) {
			if (file.get_extension().to_lower() == "abc") {
				GroomSource source;
				source.path = dir.path_join(file);
				source.kind = MetaHumanHair::groom_kind(file.get_basename(), "");
				sources.push_back(source);
			}
		}
	}
	return sources;
}

// The color of a manifest ramp at p_position (0 to 1); the stops are in order.
Color _ramp_at(const Array &p_ramp, float p_position, const Color &p_default) {
	Color previous = p_default;
	float previous_position = 0.0;
	for (int i = 0; i < p_ramp.size(); i++) {
		const Dictionary stop = p_ramp[i];
		const float position = stop.get("position", 0.0);
		const Color color = _color(stop.get("color", Variant()), p_default);
		if (p_position <= position) {
			return i == 0 ? color : previous.lerp(color, (p_position - previous_position) / MAX(position - previous_position, 1e-6f));
		}
		previous = color;
		previous_position = position;
	}
	return previous;
}

// Both ramps as a 64 x 2 linear image, for ramps with stops between their ends.
Ref<Texture2D> _ramp_texture(const Array &p_root_to_tip, const Array &p_variation, const Color &p_default) {
	Ref<Image> image = Image::create_empty(64, 2, false, Image::FORMAT_RGBAH);
	for (int x = 0; x < 64; x++) {
		image->set_pixel(x, 0, _ramp_at(p_root_to_tip, x / 63.0f, p_default));
		image->set_pixel(x, 1, _ramp_at(p_variation, x / 63.0f, p_default));
	}
	return ImageTexture::create_from_image(image);
}

// The manifest's hair_color in the uniforms the strand and shell shaders share. The colors are linear;
// source_color uniforms take sRGB.
void _set_hair_color(const Ref<ShaderMaterial> &p_material, const Dictionary &p_hair_color, bool p_shell) {
	// A groom the manifest gives no color (or an export without a manifest) comes out a dark brown.
	const Color base = _color(p_hair_color.get("color", Variant()), Color(0.035, 0.018, 0.009));
	const Dictionary ramps = p_hair_color.get("ramps", Dictionary());
	p_material->set_shader_parameter("hair_color", base.linear_to_srgb());

	// MetaHuman greys hair by giving white_amount of the strands the color at the white strand ramp's start.
	const Array white = ramps.get("white_strands", Array());
	p_material->set_shader_parameter("white_amount", CLAMP((float)p_hair_color.get("white_amount", 0.0), 0.0f, 1.0f));
	p_material->set_shader_parameter("white_color", _ramp_at(white, 0.0, Color(0.45, 0.42, 0.38)).linear_to_srgb());
	if (p_shell) {
		return;
	}
	const Array root_to_tip = ramps.get("root_to_tip", Array());
	const Array variation = ramps.get("variation", Array());
	p_material->set_shader_parameter("root_color", _ramp_at(root_to_tip, 0.0, base).linear_to_srgb());
	p_material->set_shader_parameter("tip_color", _ramp_at(root_to_tip, 1.0, base).linear_to_srgb());
	p_material->set_shader_parameter("variation_a", _ramp_at(variation, 0.0, base).linear_to_srgb());
	p_material->set_shader_parameter("variation_b", _ramp_at(variation, 1.0, base).linear_to_srgb());
	if (root_to_tip.size() > 2 || variation.size() > 2) {
		p_material->set_shader_parameter("ramp_map", _ramp_texture(root_to_tip, variation, base));
		p_material->set_shader_parameter("use_ramp_map", true);
	}
}

Ref<Material> _hair_material(Context &p_ctx, const GroomSource &p_source, bool p_shell, float p_max_width, bool p_has_groom_color) {
	const Dictionary hair_color = p_source.material.get("hair_color", Dictionary());
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_name(String(p_source.material.get("display_name", p_source.path.get_file().get_basename())) + (p_shell ? "_Shell" : "_Strands"));
	material->set_shader(_shader(p_ctx, p_shell ? "hair_shell" : "hair_strands"));
	material->set_shader_parameter("roughness", CLAMP((float)hair_color.get("roughness", 0.4), 0.1f, 1.0f));
	const bool use_groom_color = p_has_groom_color && hair_color.is_empty();
	if (hair_color.is_empty() && !use_groom_color && !p_shell) {
		WARN_PRINT(vformat("MetaHuman: no hair colour for '%s' (no manifest hair_color); using a dark brown.", p_source.path.get_file()));
	}
	material->set_shader_parameter("use_groom_color", use_groom_color ? 1.0 : 0.0);
	_set_hair_color(material, hair_color, p_shell);
	if (!p_shell) {
		material->set_shader_parameter("max_width", p_max_width);
		material->set_shader_parameter("root_scale", p_source.settings.get("root_scale", 1.0));
		material->set_shader_parameter("tip_scale", p_source.settings.get("tip_scale", 0.5));
		if (p_source.kind == MetaHumanHair::GROOM_FUZZ) {
			// Unreal's peach fuzz is thin and takes the scene's lighting: it shows as a soft rim against
			// the light. So its true coverage, no highlight of its own, and lit as the skin under it.
			material->set_shader_parameter("coverage_exponent", 1.0);
			material->set_shader_parameter("specular", 0.0);
			material->set_shader_parameter("surface_light", 1.0);
			material->set_shader(_shader(p_ctx, "hair_strands_fuzz"));
		}
	}
	return material;
}

// Root-bound groom vertices rarely use more than a few joints; 4 weights halve their skinning cost.
void _reduce_to_four_weights(Array &r_arrays) {
	const PackedInt32Array bones = r_arrays[Mesh::ARRAY_BONES];
	const PackedFloat32Array weights = r_arrays[Mesh::ARRAY_WEIGHTS];
	const int count = bones.size() / 8;
	PackedInt32Array out_bones;
	PackedFloat32Array out_weights;
	out_bones.resize(count * 4);
	out_weights.resize(count * 4);
	for (int v = 0; v < count; v++) {
		// The 8 weights are sorted strongest first by build_strands()/build_shell()'s source.
		int order[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
		for (int i = 1; i < 8; i++) {
			for (int j = i; j > 0 && weights[v * 8 + order[j]] > weights[v * 8 + order[j - 1]]; j--) {
				SWAP(order[j], order[j - 1]);
			}
		}
		float total = 0.0;
		for (int k = 0; k < 4; k++) {
			total += weights[v * 8 + order[k]];
		}
		for (int k = 0; k < 4; k++) {
			out_bones.set(v * 4 + k, bones[v * 8 + order[k]]);
			out_weights.set(v * 4 + k, total > 0.0f ? weights[v * 8 + order[k]] / total : (k == 0 ? 1.0f : 0.0f));
		}
	}
	r_arrays[Mesh::ARRAY_BONES] = out_bones;
	r_arrays[Mesh::ARRAY_WEIGHTS] = out_weights;
}

// One way a groom is drawn: strands or a shell, visible over a range of camera distances.
struct GroomRepresentation {
	bool shell = false;
	float visible_from = 0.0;
	float visible_to = 0.0; // 0 is always.
	float fade_out = 0.0; // Fades out from visible_to - fade_out to visible_to + fade_out, not at a hard edge.
	bool opaque = false; // Strands only: the hair model, depth-written and shadowed, for scalp hair and beards.
	float width_scale = 1.0; // Strands only: wider, to keep the mass of the strands left out.
	float strand_fraction = 1.0;
	int max_points = 0;
	bool shadows_only = false; // Shell only: casts the hair's shadow for strands, which cast none.
	// Strands only: from thin_from to thin_to the set leaves out its strands one by one until thin_keep of
	// them are left: the next set, or none where the shell takes over. 1 keeps them all.
	float thin_from = 0.0;
	float thin_to = 0.0;
	float thin_keep = 1.0;
	// Shell only: the shadow shell's mesh, drawn as well as casting (scalp_ribbons = None).
	bool casting_shell = false;
	// Shell only: it appears lock by lock from appear_from to appear_to.
	float appear_from = 0.0;
	float appear_to = 0.0;
};

// A groom's simulation, built once and shared by its representations.
struct GroomDynamics {
	Ref<MetaHumanHairSimulation> simulation;
	LocalVector<Vector3> guide_points; // Rest, skeleton space, guide_count * point_count.
	int point_count = 0;
	PackedStringArray mesh_names;
};

// The bones that carry a collider, or end one: a body vertex counts for the nearest of these above
// the bone it is weighted to most (which gathers the correctives and twist bones in).
const char *const COLLIDER_BONES[] = { "head", "neck_01", "neck_02", "spine_03", "spine_04", "spine_05",
	"clavicle_l", "clavicle_r", "upperarm_l", "upperarm_r", "lowerarm_l", "lowerarm_r" };

// The rest positions of the body's and the clothing's vertices (LOD 0), by collider bone.
typedef HashMap<String, LocalVector<Vector3>> ColliderVertices;

ColliderVertices _collider_vertices(const Context &p_ctx) {
	ColliderVertices result;
	const int bone_count = p_ctx.skeleton->get_bone_count();
	LocalVector<int> group;
	group.resize(bone_count);
	for (int i = 0; i < bone_count; i++) {
		group[i] = -1;
		for (int b = i; b >= 0 && group[i] < 0; b = p_ctx.skeleton->get_bone_parent(b)) {
			const String name = p_ctx.skeleton->get_bone_name(b);
			for (const char *collider_bone : COLLIDER_BONES) {
				if (name == collider_bone) {
					group[i] = b;
					break;
				}
			}
		}
	}
	for (int i = 0; i < p_ctx.skeleton->get_child_count(); i++) {
		ImporterMeshInstance3D *instance = Object::cast_to<ImporterMeshInstance3D>(p_ctx.skeleton->get_child(i));
		// Coarser LODs begin farther away; grooms are not the body.
		if (!instance || instance->get_mesh().is_null() || instance->get_visibility_range_begin() > 0.0f) {
			continue;
		}
		const String instance_name = instance->get_name();
		if (instance_name.ends_with("_strands") || instance_name.ends_with("_shell") || instance_name.ends_with("_shadow")) {
			continue;
		}
		const Ref<ImporterMesh> mesh = instance->get_mesh();
		for (int s = 0; s < mesh->get_surface_count(); s++) {
			const Array arrays = mesh->get_surface_arrays(s);
			const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
			const PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
			const PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
			if (vertices.is_empty() || bones.size() != weights.size()) {
				continue;
			}
			const int per_vertex = bones.size() / vertices.size();
			for (int v = 0; v < vertices.size(); v++) {
				int bone = -1;
				float best = 0.0;
				for (int k = 0; k < per_vertex; k++) {
					if (weights[v * per_vertex + k] > best) {
						best = weights[v * per_vertex + k];
						bone = bones[v * per_vertex + k];
					}
				}
				// The importer's Skin binds bone i at index i.
				if (bone >= 0 && bone < bone_count && group[bone] >= 0) {
					result[p_ctx.skeleton->get_bone_name(group[bone])].push_back(vertices[v]);
				}
			}
		}
	}
	return result;
}

// The radius of a capsule around the segment a-b, fitted to the vertices of the given bones that lie
// beside it, or p_fallback when there are too few to tell.
float _fit_radius(const ColliderVertices &p_vertices, std::initializer_list<String> p_bones, const Vector3 &p_a, const Vector3 &p_b, float p_fallback) {
	const Vector3 axis = p_b - p_a;
	const float length_squared = axis.length_squared();
	LocalVector<float> distances;
	for (const String &bone : p_bones) {
		const LocalVector<Vector3> *vertices = p_vertices.getptr(bone);
		if (!vertices) {
			continue;
		}
		for (const Vector3 &v : *vertices) {
			const float t = length_squared > 1e-8f ? (float)(v - p_a).dot(axis) / length_squared : 0.0f;
			if (t >= 0.0f && t <= 1.0f) {
				distances.push_back(v.distance_to(p_a + axis * t));
			}
		}
	}
	if (distances.size() < 16) {
		return p_fallback;
	}
	distances.sort();
	return CLAMP(distances[distances.size() * 3 / 4], p_fallback * 0.5f, p_fallback * 1.8f);
}

// Colliders for the scalp groom: a sphere for the skull, fitted to the head's vertices above the head
// joint, then capsules for the neck, the upper back and each shoulder, as thick as the body and the
// clothes there.
void _add_colliders(const Context &p_ctx, const Ref<MetaHumanHairSimulation> &p_simulation, const LocalVector<Vector3> &p_head_vertices, const ColliderVertices &p_body_vertices) {
	PackedInt32Array bones;
	PackedVector3Array offsets;
	PackedVector3Array tails;
	PackedFloat32Array radii;
	const auto add = [&](int p_bone, const Vector3 &p_a, const Vector3 &p_b, float p_radius) {
		const Transform3D inverse = p_ctx.global_rests[p_bone].affine_inverse();
		bones.push_back(p_bone);
		offsets.push_back(inverse.xform(p_a));
		tails.push_back(inverse.xform(p_b));
		radii.push_back(p_radius);
	};
	const int head = p_ctx.skeleton->find_bone("head");
	if (head >= 0 && !p_head_vertices.is_empty()) {
		const float head_y = p_ctx.global_rests[head].origin.y;
		Vector3 sum;
		int count = 0;
		for (const Vector3 &v : p_head_vertices) {
			if (v.y > head_y + 0.03) {
				sum += v;
				count++;
			}
		}
		if (count > 0) {
			const Vector3 center = sum / count;
			float distance = 0.0;
			for (const Vector3 &v : p_head_vertices) {
				if (v.y > head_y + 0.03) {
					distance += v.distance_to(center);
				}
			}
			// The mean distance overstates the radius where the skull is narrow; hair sits on it.
			add(head, center, center, distance / count * 0.85);
		}
	}
	const auto origin = [&](int p_bone) { return p_ctx.global_rests[p_bone].origin; };
	const int neck = p_ctx.skeleton->find_bone("neck_01");
	if (head < 0 || neck < 0) {
		WARN_PRINT("MetaHuman: the skeleton has no 'head' or 'neck_01' bone, so the hair will pass through the head or the neck.");
	}
	if (neck >= 0 && head >= 0) {
		add(neck, origin(neck), origin(head), _fit_radius(p_body_vertices, { "neck_01", "neck_02" }, origin(neck), origin(head), 0.055));
	}
	const int spine = p_ctx.skeleton->find_bone("spine_04");
	if (spine >= 0 && neck >= 0) {
		const float radius = _fit_radius(p_body_vertices, { "spine_04", "spine_05" }, origin(spine), origin(neck), 0.1);
		// The capsule's round end stops at the neck joint. Centred there, a ball as thick as the chest
		// reaches the ears and throws the hair out sideways when the head tilts into it (task 1086).
		add(spine, origin(spine), origin(neck).move_toward(origin(spine), radius), radius);
	}
	for (const char *side : { "l", "r" }) {
		const String clavicle_name = String("clavicle_") + side;
		const String upperarm_name = String("upperarm_") + side;
		const int clavicle = p_ctx.skeleton->find_bone(clavicle_name);
		const int upperarm = p_ctx.skeleton->find_bone(upperarm_name);
		if (clavicle >= 0 && upperarm >= 0) {
			add(clavicle, origin(clavicle), origin(upperarm), _fit_radius(p_body_vertices, { clavicle_name, upperarm_name }, origin(clavicle), origin(upperarm), 0.065));
		}
	}
	p_simulation->set_collider_bones(bones);
	p_simulation->set_collider_offsets(offsets);
	p_simulation->set_collider_tails(tails);
	p_simulation->set_collider_radii(radii);
}

bool _build_dynamics(Context &p_ctx, const MetaHumanGroom &p_groom, float p_collision_radius, const ColliderVertices &p_body_vertices, GroomDynamics &r_dynamics) {
	const int point_count = p_ctx.option("metahuman/hair/guide_points", 16);
	PackedVector3Array rest;
	PackedInt32Array root_bones;
	PackedFloat32Array root_weights;
	LocalVector<Vector3> points;
	int bones8[8];
	float weights8[8];
	for (uint32_t c = 0; c < p_groom.get_curve_count(); c++) {
		if (!p_groom.is_guide[c]) {
			continue;
		}
		MetaHumanHair::resample_curve(p_groom, c, point_count, points);
		for (const Vector3 &q : points) {
			rest.push_back(q);
			r_dynamics.guide_points.push_back(q);
		}
		// The root binding's 4 strongest weights, renormalized.
		p_ctx.head_surface.get_weights(p_ctx.head_surface.nearest(points[0]), bones8, weights8);
		float total = 0.0;
		for (int k = 0; k < 4; k++) {
			total += weights8[k];
		}
		for (int k = 0; k < 4; k++) {
			root_bones.push_back(bones8[k]);
			root_weights.push_back(total > 0.0f ? weights8[k] / total : (k == 0 ? 1.0f : 0.0f));
		}
	}
	if (rest.is_empty()) {
		return false;
	}
	r_dynamics.point_count = point_count;
	r_dynamics.simulation.instantiate();
	r_dynamics.simulation->set_name("HairSimulation");
	r_dynamics.simulation->set_point_count(point_count);
	r_dynamics.simulation->set_rest_points(rest);
	r_dynamics.simulation->set_root_bones(root_bones);
	r_dynamics.simulation->set_root_weights(root_weights);
	_add_colliders(p_ctx, r_dynamics.simulation, p_ctx.head_vertices, p_body_vertices);
	// Unreal's radius is for its own solver and bodies (Ava's hair says 5 cm); here it is a margin around
	// colliders fitted to the skin and the clothes, so more than a centimetre only holds hair off them.
	r_dynamics.simulation->set_collision_margin(MIN(p_collision_radius, 0.01f));
	return true;
}

void _add_groom_instance(Context &p_ctx, const GroomSource &p_source, const MetaHumanGroom &p_groom, const MetaHumanHair::HairVolume &p_volume, const GroomRepresentation &p_rep, GroomDynamics *p_dynamics, const String &p_suffix) {
	const float distance_scale = p_ctx.option("metahuman/lods/distance_scale", 1.0f);
	Array arrays;
	float max_width = 0.0;
	bool built = false;
	if (p_rep.shell) {
		MetaHumanHair::ShellSettings settings;
		settings.voxel_size = p_ctx.option("metahuman/hair/shell_voxel_size_mm", 3.0f) * 0.001f;
		settings.target_triangles = p_ctx.option("metahuman/hair/shell_triangles", 8000);
		if (p_dynamics) {
			settings.guide_points = &p_dynamics->guide_points;
			settings.guide_point_count = p_dynamics->point_count;
		}
		built = MetaHumanHair::build_shell(p_groom, p_ctx.head_surface, settings, arrays);
	} else {
		MetaHumanHair::StrandSettings settings;
		settings.strand_fraction = p_rep.strand_fraction;
		settings.max_points = p_rep.max_points;
		settings.with_guides = p_dynamics != nullptr;
		settings.with_rank = p_rep.thin_keep < 1.0f;
		settings.volume = p_volume.is_empty() ? nullptr : &p_volume;
		settings.skin_normals = p_source.kind == MetaHumanHair::GROOM_FUZZ;
		// The groom gives Ava's fuzz six points a hair, 1.3 mm long at the median. Through three of them it strays
		// under 0.1 mm from that on 95 hairs in 100 (half a pixel at 0.35 m is 0.12 mm), in 4 triangles instead of 10
		// (task 1120).
		settings.kept_points = p_source.kind == MetaHumanHair::GROOM_FUZZ ? FUZZ_POINTS : 0;
		built = MetaHumanHair::build_strands(p_groom, p_ctx.head_surface, settings, arrays, max_width);
	}
	if (!built) {
		WARN_PRINT(vformat("MetaHuman: groom '%s' produced no geometry.", p_source.path));
		return;
	}
	_reduce_to_four_weights(arrays);
	if (p_rep.shell) {
		// The shell wraps the voxels round the strands, so it is drawn in to the strands' outline. Its shadow copy goes
		// a little less far: the strands lie inside it, and its shadow spares the outer ones.
		PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
		const PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
		for (int i = 0; i < vertices.size(); i++) {
			vertices.set(i, vertices[i] - normals[i] * (p_rep.shadows_only || p_rep.casting_shell ? SHADOW_SHELL_INSET : SHELL_INSET));
		}
		arrays[Mesh::ARRAY_VERTEX] = vertices;
	}

	Ref<ShaderMaterial> material = _hair_material(p_ctx, p_source, p_rep.shell, max_width, MetaHumanHair::groom_color_is_color(p_groom));
	if (p_rep.casting_shell) {
		material->set_shader(_shader(p_ctx, "hair_shell_cast"));
	}
	if (p_rep.shadows_only || p_rep.casting_shell) {
		material->set_shader_parameter("shadow_offset", MetaHumanShaders::HAIR_SHADOW_OFFSET);
	}
	if (!p_rep.shell) {
		material->set_shader_parameter("width_scale", p_rep.width_scale);
		if (p_rep.opaque) {
			const bool hashed = p_ctx.option("metahuman/hair/scalp_strand_coverage", (int)SCALP_COVERAGE_SOLID) == SCALP_COVERAGE_HASHED;
			material->set_shader(_shader(p_ctx, hashed ? "hair_strands_hashed" : "hair_strands_opaque"));
			material->set_shader_parameter("root_darkening", 0.5);
			material->set_shader_parameter("min_pixel_width", 0.75);
		}
		if (p_rep.thin_keep < 1.0f) {
			material->set_shader_parameter("thin_begin", p_rep.thin_from * distance_scale);
			material->set_shader_parameter("thin_end", p_rep.thin_to * distance_scale);
			material->set_shader_parameter("thin_keep", p_rep.thin_keep);
		}
	}
	const String name = p_source.path.get_file().get_basename() + (p_rep.shell ? (p_rep.shadows_only ? "_shadow" : "_shell") : "_strands") + p_suffix;
	Ref<ImporterMesh> mesh;
	mesh.instantiate();
	mesh->set_name(name);
	const bool has_guides = arrays[Mesh::ARRAY_CUSTOM0].get_type() == Variant::PACKED_FLOAT32_ARRAY;
	uint64_t format = has_guides ? (uint64_t(Mesh::ARRAY_CUSTOM_RGBA_FLOAT) << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT) : 0;
	if (arrays[Mesh::ARRAY_CUSTOM1].get_type() == Variant::PACKED_FLOAT32_ARRAY) {
		format |= uint64_t(Mesh::ARRAY_CUSTOM_R_FLOAT) << Mesh::ARRAY_FORMAT_CUSTOM1_SHIFT;
	}
	if (p_rep.appear_to > p_rep.appear_from) {
		material->set_shader_parameter("appear_begin", p_rep.appear_from * distance_scale);
		material->set_shader_parameter("appear_end", p_rep.appear_to * distance_scale);
	}
	if (p_rep.thin_keep < 1.0f || p_rep.appear_to > p_rep.appear_from) {
		// The point the renderer measures the visibility range to, for the shader to measure to as well.
		AABB bounds;
		const PackedVector3Array points = arrays[Mesh::ARRAY_VERTEX];
		for (int i = 0; i < points.size(); i++) {
			if (i == 0) {
				bounds.position = points[i];
			} else {
				bounds.expand_to(points[i]);
			}
		}
		material->set_shader_parameter("thin_center", bounds.get_center());
	}
	mesh->add_surface(Mesh::PRIMITIVE_TRIANGLES, arrays, TypedArray<Array>(), Dictionary(), material, material->get_name(), format);
	if (has_guides && p_dynamics) {
		p_dynamics->mesh_names.push_back(name);
	}

	ImporterMeshInstance3D *instance = memnew(ImporterMeshInstance3D);
	instance->set_name(name);
	instance->set_mesh(mesh);
	instance->set_skin(p_ctx.skin);
	instance->set_skeleton_path(NodePath(".."));
	instance->set_visibility_range_begin(p_rep.visible_from * distance_scale);
	instance->set_visibility_range_end(p_rep.visible_to * distance_scale);
	if (p_rep.fade_out > 0.0f) {
		instance->set_visibility_range_end_margin(p_rep.fade_out * distance_scale);
		instance->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_SELF);
	}
	// Representations that thin or appear hand over at hard edges, with no margin, but are in fade mode all
	// the same: MetaHumanRig gives the meshes that are not a hysteresis, which would move an edge away from
	// where the thinning has finished.
	if (p_rep.thin_keep < 1.0f || p_rep.appear_to > p_rep.appear_from) {
		instance->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_SELF);
	}
	if (!p_rep.shell) {
		// Blended strands draw no shadow anyway. Opaque scalp strands would, but hundreds of thousands
		// of triangles in every shadow map cost more than the hair's shadow is worth: a shadows-only
		// shell casts it instead (the shell's own shading differs, its shadow hardly).
		instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	} else if (p_rep.shadows_only) {
		instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_SHADOWS_ONLY);
	}
	p_ctx.skeleton->add_child(instance, true);
	instance->set_owner(p_ctx.skeleton->get_owner());
	const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
	print_verbose(vformat("MetaHuman: groom '%s': %d curves, %d triangles as %s.", p_source.path, p_groom.get_curve_count(), indices.size() / 3, p_rep.shell ? "a shell" : "strands"));
}

void _add_grooms(Context &p_ctx, const Vector<GroomSource> &p_sources) {
	ERR_FAIL_COND_MSG(p_ctx.head_surface.is_empty(), "MetaHuman: no head LOD 0 to bind the grooms to.");
	const float strand_fraction = p_ctx.option("metahuman/hair/strand_fraction", 1.0f);
	const ColliderVertices body_vertices = _collider_vertices(p_ctx);
	for (const GroomSource &source : p_sources) {
		using namespace MetaHumanHair;
		Vector<GroomRepresentation> reps;
		Vector<String> suffixes; // Per representation, to keep the mesh names apart.
		MetaHumanGroom groom;
		bool loaded = false;
		const auto load = [&]() {
			if (!loaded) {
				loaded = MetaHumanGroom::load(source.path, groom) == OK;
			}
			return loaded;
		};
		const auto add = [&](const GroomRepresentation &p_rep, const String &p_suffix = String()) {
			reps.push_back(p_rep);
			suffixes.push_back(p_suffix);
		};
		switch (source.kind) {
			case GROOM_SCALP: {
				const int mode = p_ctx.option("metahuman/hair/scalp", (int)SCALP_STRANDS);
				const float switch_distance = p_ctx.option("metahuman/hair/scalp_strand_distance", 6.0f);
				// Ribbons are left out only where the strand pass draws the strands.
				const int ribbons = mode == SCALP_STRANDS && bool(p_ctx.option("metahuman/hair/strand_pass", false))
						? int(p_ctx.option("metahuman/hair/scalp_ribbons", (int)SCALP_RIBBONS_ALL))
						: (int)SCALP_RIBBONS_ALL;
				if (mode == SCALP_STRANDS && ribbons != SCALP_RIBBONS_NONE) {
					// Fewer and wider strands with distance: the same mass of hair for fewer triangles.
					const float fraction = p_ctx.option("metahuman/hair/scalp_strand_fraction", 0.4f);
					const int points = p_ctx.option("metahuman/hair/scalp_strand_points", 10);
					static const float tier_end[] = { 1.5f, 3.0f, 0.0f };
					static const float tier_share[] = { 1.0f, 0.5f, 0.25f };
					static const float tier_points[] = { 1.0f, 0.75f, 0.6f };
					static const char *tier_suffix[] = { "", "_mid", "_far" };
					float from = 0.0f;
					// The far step alone stands in from the camera to the shell.
					for (int tier = ribbons == SCALP_RIBBONS_FAR ? 2 : 0; tier < 3 && from < switch_distance; tier++) {
						GroomRepresentation strands;
						strands.opaque = true;
						strands.strand_fraction = fraction * tier_share[tier];
						strands.width_scale = 1.0f / tier_share[tier];
						strands.max_points = MAX(4, (int)Math::round(points * tier_points[tier]));
						strands.visible_from = from;
						const float to = tier_end[tier] > 0.0f ? MIN(tier_end[tier], switch_distance) : switch_distance;
						strands.visible_to = to;
						// Nothing fades: a fading mesh is drawn blended, with no depth prepass, and every strand behind
						// another is shaded. The set thins to what takes over from it instead.
						if (to < switch_distance) {
							// Into the next strand set, which is half of this one: thinned to it just short of the
							// handover, then both are drawn for a few centimetres (they are the same strands, so
							// the overlap costs little and no distance leaves a gap).
							strands.thin_from = to * THIN_FROM;
							strands.thin_to = to * THIN_TO;
							strands.thin_keep = tier_share[tier + 1] / tier_share[tier];
							strands.visible_to = to * THIN_OVERLAP;
						} else {
							// Into the shell: the strands go while it is already there behind them.
							strands.thin_from = to;
							strands.thin_to = to * SHELL_STRANDS_GONE;
							strands.thin_keep = 0.0f;
							strands.visible_to = to * SHELL_STRANDS_GONE * THIN_OVERLAP;
						}
						add(strands, tier_suffix[tier]);
						from = to;
					}
					GroomRepresentation shadow;
					shadow.shell = true;
					shadow.shadows_only = true;
					shadow.visible_to = switch_distance;
					add(shadow);
				}
				if (ribbons == SCALP_RIBBONS_NONE) {
					// The shell is the stand-in at every distance, and what casts the strands' shadow.
					GroomRepresentation shell;
					shell.shell = true;
					shell.casting_shell = true;
					add(shell);
				} else if (mode == SCALP_STRANDS || mode == SCALP_SHELL) {
					GroomRepresentation shell;
					shell.shell = true;
					shell.visible_from = mode == SCALP_STRANDS ? switch_distance : 0.0f;
					if (mode == SCALP_STRANDS) {
						shell.visible_from = switch_distance * SHELL_APPEAR_FROM;
						shell.appear_from = switch_distance * SHELL_APPEAR_FROM;
						shell.appear_to = switch_distance * SHELL_APPEAR_TO;
					}
					add(shell);
				}
			} break;
			case GROOM_EYEBROWS:
				if (p_ctx.option("metahuman/hair/eyebrows", (int)STRANDS_ON) == STRANDS_ON) {
					GroomRepresentation strands;
					strands.strand_fraction = strand_fraction;
					strands.visible_to = FACE_LOD_DISTANCES[3];
					add(strands);
				}
				break;
			case GROOM_EYELASHES:
				if (p_ctx.groom_eyelashes) {
					GroomRepresentation strands;
					strands.strand_fraction = strand_fraction;
					strands.visible_to = FACE_LOD_DISTANCES[3];
					add(strands);
				}
				break;
			case GROOM_FUZZ:
				if (p_ctx.option("metahuman/hair/fuzz", (int)STRANDS_NONE) == STRANDS_ON) {
					GroomRepresentation strands;
					strands.strand_fraction = strand_fraction;
					strands.visible_to = FUZZ_DISTANCE;
					strands.fade_out = FUZZ_FADE;
					add(strands);
				}
				break;
			case GROOM_UNKNOWN:
			case GROOM_BEARD:
			case GROOM_MUSTACHE:
				// Beards, moustaches and grooms of other names: short face grooms, bound to the head like the brows,
				// without a shell or a simulation.
				if (p_ctx.option("metahuman/hair/beard", (int)STRANDS_ON) == STRANDS_ON && load()) {
					double length = 0.0;
					for (uint32_t c = 0; c < groom.get_curve_count(); c++) {
						for (uint32_t i = groom.curve_offsets[c] + 1; i < groom.curve_offsets[c + 1]; i++) {
							length += groom.points[i].distance_to(groom.points[i - 1]);
						}
					}
					GroomRepresentation strands;
					strands.strand_fraction = strand_fraction;
					strands.visible_to = FACE_LOD_DISTANCES[3];
					// A dense beard has to sort against itself; stubble blends like the brows.
					strands.opaque = groom.get_curve_count() > 5000 && length / groom.get_curve_count() > 0.005;
					add(strands);
					if (source.kind == GROOM_UNKNOWN) {
						print_verbose(vformat("MetaHuman: groom '%s' is of no known kind; drawn as a short face groom.", source.path));
					}
				}
				break;
		}
		if (reps.is_empty() || !load()) {
			continue;
		}
		// What is drawn also shadows: itself and the skin.
		if (source.kind == GROOM_SCALP) {
			p_ctx.scalp_strands.append(groom);
		}
		if (source.kind != GROOM_FUZZ && source.kind != GROOM_UNKNOWN) {
			p_ctx.all_strands.append(groom);
		}
		if (source.kind == GROOM_EYEBROWS) {
			for (uint32_t c = 0; c < groom.get_curve_count(); c++) {
				if (!groom.is_guide[c] && groom.get_curve_size(c) > 0) {
					p_ctx.brow_roots.push_back(groom.points[groom.curve_offsets[c]]);
				}
			}
		}
		HairVolume volume;
		for (const GroomRepresentation &rep : reps) {
			if (!rep.shell && rep.opaque) {
				volume.build(groom);
				break;
			}
		}
		if (source.kind == GROOM_SCALP && p_ctx.option("metahuman/hair/strand_pass", false) && int(p_ctx.option("metahuman/hair/scalp_ribbons", (int)SCALP_RIBBONS_ALL)) != SCALP_RIBBONS_ALL) {
			// The strand pass takes its colors and widths from the near step's material, which is not made.
			const Ref<ShaderMaterial> material = _hair_material(p_ctx, source, false, 0.0f, MetaHumanHair::groom_color_is_color(groom));
			material->set_shader_parameter("root_darkening", 0.5);
			material->set_shader_parameter("width_scale", 1.0);
			p_ctx.strand_materials.insert(source.path, material);
		}
		GroomDynamics dynamics;
		const bool dynamic = source.kind == GROOM_SCALP && source.simulate && p_ctx.option("metahuman/hair/dynamic", true) &&
				_build_dynamics(p_ctx, groom, source.collision_radius, body_vertices, dynamics);
		for (int i = 0; i < reps.size(); i++) {
			_add_groom_instance(p_ctx, source, groom, volume, reps[i], dynamic ? &dynamics : nullptr, suffixes[i]);
		}
		if (dynamic && !dynamics.mesh_names.is_empty()) {
			MetaHumanHairSimulator *simulator = memnew(MetaHumanHairSimulator);
			// Past the distance where strands give way to the shell (and its fade), the hair is too
			// small for its sway to show.
			const float shell_distance = p_ctx.option("metahuman/hair/scalp_strand_distance", 6.0f);
			simulator->set_simulation_distance(MAX(shell_distance + 0.5f, shell_distance * SHELL_STRANDS_GONE * THIN_OVERLAP) * float(p_ctx.option("metahuman/lods/distance_scale", 1.0f)));
			simulator->set_name(source.path.get_file().get_basename().capitalize().replace(" ", "") + "Simulator");
			simulator->set_simulation(dynamics.simulation);
			TypedArray<NodePath> meshes;
			for (const String &mesh_name : dynamics.mesh_names) {
				meshes.push_back(NodePath("../" + mesh_name));
			}
			simulator->set_hair_meshes(meshes);
			// After MetaHumanRig in the modifier order: the hair follows the posed face and neck.
			p_ctx.pending_modifiers.push_back(simulator);
		}
	}
}

// Hair shadows: the density grids, the scalp mask and the node that keeps the grids on the head.
void _add_hair_shadows(Context &p_ctx, const Vector<GroomSource> &p_sources) {
	using namespace MetaHumanHairShadowImport;
	Ref<Texture2D> mask;
	Color tint;
	if (p_ctx.option("metahuman/hair/scalp_mask", true) && !p_ctx.head_arrays.is_empty() &&
			!(p_ctx.scalp_strands.is_empty() && p_ctx.brow_roots.is_empty())) {
		const Ref<Image> image = bake_root_mask(p_ctx.head_arrays, p_ctx.scalp_strands.roots, p_ctx.brow_roots, 512);
		if (image.is_valid()) {
			image->generate_mipmaps();
			mask = ImageTexture::create_from_image(image);
		}
		// The color of the hair at its root: the scalp groom's, else the brows'.
		Color color(0.035, 0.018, 0.009);
		for (const GroomSource &source : p_sources) {
			const Dictionary hair_color = source.material.get("hair_color", Dictionary());
			if ((source.kind == MetaHumanHair::GROOM_SCALP || source.kind == MetaHumanHair::GROOM_EYEBROWS) && hair_color.has("color")) {
				const Color base = _color(hair_color["color"], color);
				color = _ramp_at(Dictionary(hair_color.get("ramps", Dictionary())).get("root_to_tip", Array()), 0.0, base);
				if (source.kind == MetaHumanHair::GROOM_SCALP) {
					break;
				}
			}
		}
		tint = Color(Math::sqrt(color.r), Math::sqrt(color.g), Math::sqrt(color.b)).linear_to_srgb();
	}

	const Ref<MetaHumanHairDensity> hair_density = p_ctx.option("metahuman/hair/density_shadow", true)
			? build_density(p_ctx.scalp_strands, p_ctx.head_occluder, OCCLUDER_SCALE)
			: Ref<MetaHumanHairDensity>();
	const Ref<MetaHumanHairDensity> skin_density = p_ctx.option("metahuman/hair/skin_occlusion", true)
			? build_density(p_ctx.all_strands, Ref<TriangleMesh>(), 1.0f)
			: Ref<MetaHumanHairDensity>();

	TypedArray<NodePath> hair_meshes;
	TypedArray<NodePath> skin_meshes;
	for (int i = 0; i < p_ctx.skeleton->get_child_count(); i++) {
		ImporterMeshInstance3D *instance = Object::cast_to<ImporterMeshInstance3D>(p_ctx.skeleton->get_child(i));
		if (!instance || instance->get_mesh().is_null()) {
			continue;
		}
		const Ref<ImporterMesh> mesh = instance->get_mesh();
		for (int s = 0; s < mesh->get_surface_count(); s++) {
			const Ref<ShaderMaterial> material = mesh->get_surface_material(s);
			if (material.is_null() || material->get_shader().is_null()) {
				continue;
			}
			const String code = material->get_shader()->get_code();
			const NodePath path("../" + String(instance->get_name()));
			if (code.contains("#define HAIR_DENSITY_SHADOW")) {
				hair_meshes.push_back(path);
			}
			if (code.contains("uniform float hair_occlusion_density")) {
				skin_meshes.push_back(path);
				// Fuzz counts three times over: it has none of the skin's baked occlusion or bent normal, and must not
				// stay lit in a crevice the skin around it has gone dark in.
				const float denser = code.contains("uniform float surface_light") ? 3.0f : 1.0f;
				material->set_shader_parameter("hair_occlusion_density", denser * float(p_ctx.option("metahuman/hair/skin_occlusion_density", 3.0f)));
				material->set_shader_parameter("hair_occlusion_light", p_ctx.option("metahuman/hair/skin_occlusion_light", 0.7f));
			}
			// The mask is in the head's UVs: the other skin keeps its black default.
			if (mask.is_valid() && code.contains("sampler2D scalp_mask") && String(instance->get_name()).begins_with("head_lod")) {
				material->set_shader_parameter("scalp_mask", mask);
				material->set_shader_parameter("scalp_tint", tint);
			}
			break;
		}
	}
	if ((hair_density.is_null() || hair_meshes.is_empty()) && (skin_density.is_null() || skin_meshes.is_empty())) {
		return;
	}
	MetaHumanHairShadow *shadow = memnew(MetaHumanHairShadow);
	shadow->set_name("HairShadow");
	shadow->set_hair_density(hair_density);
	shadow->set_skin_density(skin_density);
	shadow->set_hair_meshes(hair_meshes);
	shadow->set_skin_meshes(skin_meshes);
	// After the rig, which poses the head.
	p_ctx.pending_modifiers.push_back(shadow);
}

// Clothing ---------------------------------------------------------------------------------------

#ifdef MODULE_FBX_ENABLED
void _collect_importer_meshes(Node *p_node, LocalVector<ImporterMeshInstance3D *> &r_list) {
	if (ImporterMeshInstance3D *mi = Object::cast_to<ImporterMeshInstance3D>(p_node)) {
		r_list.push_back(mi);
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect_importer_meshes(p_node->get_child(i), r_list);
	}
}

// The transform from p_node's space to p_root's, for nodes not in a tree.
Transform3D _transform_to(Node *p_node, Node *p_root) {
	Transform3D xform;
	for (Node *n = p_node; n && n != p_root; n = n->get_parent()) {
		if (Node3D *n3d = Object::cast_to<Node3D>(n)) {
			xform = n3d->get_transform() * xform;
		}
	}
	return xform;
}

// FBX exports name the root `Root`; the DNA calls it `root`.
int _find_bone_any_case(Skeleton3D *p_skeleton, const String &p_name) {
	const int bone = p_skeleton->find_bone(p_name);
	if (bone >= 0) {
		return bone;
	}
	const String lower = p_name.to_lower();
	for (int i = 0; i < p_skeleton->get_bone_count(); i++) {
		if (p_skeleton->get_bone_name(i).to_lower() == lower) {
			return i;
		}
	}
	return -1;
}

Skeleton3D *_find_skeleton(Node *p_node) {
	if (Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(p_node)) {
		return skeleton;
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		if (Skeleton3D *skeleton = _find_skeleton(p_node->get_child(i))) {
			return skeleton;
		}
	}
	return nullptr;
}

void _add_clothing(Context &p_ctx, const Dictionary &p_component) {
	const String path = p_ctx.folder.path_join(String(p_component.get("path", "")));
	if (!FileAccess::exists(path)) {
		WARN_PRINT(vformat("MetaHuman: clothing '%s' is missing.", path));
		return;
	}
	Ref<FBXDocument> fbx;
	fbx.instantiate();
	Ref<FBXState> state;
	state.instantiate();
	state->set_handle_binary_image_mode(GLTFState::HANDLE_BINARY_IMAGE_MODE_DISCARD_TEXTURES);
	Error err = fbx->append_from_file(ProjectSettings::get_singleton()->globalize_path(path), state, EditorSceneFormatImporter::IMPORT_USE_NAMED_SKIN_BINDS, path.get_base_dir());
	ERR_FAIL_COND_MSG(err != OK, vformat("MetaHuman: could not read the clothing '%s'.", path));
	Node *root = fbx->generate_scene(state);
	ERR_FAIL_NULL(root);

	Skeleton3D *fbx_skeleton = _find_skeleton(root);
	const Transform3D skeleton_to_scene = fbx_skeleton ? _transform_to(fbx_skeleton, root) : Transform3D();
	LocalVector<ImporterMeshInstance3D *> instances;
	_collect_importer_meshes(root, instances);

	// Materials by slot name, from the component's material list.
	HashMap<String, String> material_by_slot;
	HashMap<int, String> material_by_index;
	const Array component_materials = p_component.get("materials", Array());
	for (int i = 0; i < component_materials.size(); i++) {
		const Dictionary m = component_materials[i];
		material_by_slot.insert(m.get("slot", ""), m.get("name", ""));
		material_by_index.insert((int)m.get("source_index", i), m.get("name", ""));
	}

	double worst_rest_mismatch = 0.0;
	HashSet<String> reported_bones;
	for (ImporterMeshInstance3D *source : instances) {
		const Ref<ImporterMesh> source_mesh = source->get_mesh();
		const Ref<Skin> source_skin = source->get_skin();
		if (source_mesh.is_null()) {
			continue;
		}

		// Bind index in the FBX skin -> our bone, and the vertex transform from the FBX's bind
		// space into our skeleton's rest space.
		LocalVector<int> bind_bones;
		LocalVector<Transform3D> bind_to_rest;
		if (source_skin.is_valid()) {
			// Only a bind some vertex is weighted to needs a bone: Unreal's exports bind every joint.
			const LocalVector<int> weighted = metahuman_count_bind_weights(source_mesh, source_skin->get_bind_count());
			for (int b = 0; b < source_skin->get_bind_count(); b++) {
				StringName bind_name = source_skin->get_bind_name(b);
				if (bind_name == StringName() && fbx_skeleton && source_skin->get_bind_bone(b) >= 0) {
					bind_name = fbx_skeleton->get_bone_name(source_skin->get_bind_bone(b));
				}
				const int bone = _find_bone_any_case(p_ctx.skeleton, bind_name);
				bind_bones.push_back(bone);
				if (bone < 0) {
					if (weighted[b] == 0) {
						print_verbose(vformat("MetaHuman: clothing '%s': unweighted bind '%s' has no bone in the DNA skeleton; dropped.", path, bind_name));
					} else if (!reported_bones.has(bind_name)) {
						reported_bones.insert(bind_name);
						WARN_PRINT(vformat("MetaHuman: clothing '%s': bone '%s' is not in the DNA skeleton, and %d vertices of '%s' are weighted to it; they follow the root.", path, bind_name, weighted[b], source->get_name()));
					}
					bind_to_rest.push_back(Transform3D());
					continue;
				}
				// At rest the FBX skins a vertex to G_fbx * bind_fbx * v, in its skeleton's space; its
				// scene then turns that Y-up (FBX skeletons from Unreal are Z-up). Place the vertex
				// there, which is our rest space when both skeletons agree.
				Transform3D fbx_global = skeleton_to_scene;
				if (fbx_skeleton) {
					const int fbx_bone = fbx_skeleton->find_bone(bind_name);
					if (fbx_bone >= 0) {
						fbx_global = skeleton_to_scene * fbx_skeleton->get_bone_global_rest(fbx_bone);
					}
				}
				bind_to_rest.push_back(fbx_global * source_skin->get_bind_pose(b));
				worst_rest_mismatch = MAX(worst_rest_mismatch, (double)fbx_global.origin.distance_to(p_ctx.global_rests[bone].origin));
			}
		}

		Ref<ImporterMesh> mesh;
		mesh.instantiate();
		mesh->set_name(source_mesh->get_name());
		for (int s = 0; s < source_mesh->get_surface_count(); s++) {
			Array arrays = source_mesh->get_surface_arrays(s);
			const uint64_t format = source_mesh->get_surface_format(s);
			const int weights_per_vertex = (format & Mesh::ARRAY_FLAG_USE_8_BONE_WEIGHTS) ? 8 : 4;
			PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
			PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
			PackedFloat32Array tangents = arrays[Mesh::ARRAY_TANGENT];
			PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
			const PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
			const bool skinned = !bind_bones.is_empty() && bones.size() == vertices.size() * weights_per_vertex;
			for (int v = 0; v < vertices.size(); v++) {
				Transform3D to_rest;
				if (skinned) {
					// The strongest influence's bind space decides; for a consistent FBX all agree.
					int best = 0;
					for (int k = 1; k < weights_per_vertex; k++) {
						if (weights[v * weights_per_vertex + k] > weights[v * weights_per_vertex + best]) {
							best = k;
						}
					}
					const int bind = bones[v * weights_per_vertex + best];
					if (bind >= 0 && bind < (int)bind_to_rest.size()) {
						to_rest = bind_to_rest[bind];
					}
					for (int k = 0; k < weights_per_vertex; k++) {
						const int b = bones[v * weights_per_vertex + k];
						bones.write[v * weights_per_vertex + k] = (b >= 0 && b < (int)bind_bones.size() && bind_bones[b] >= 0) ? bind_bones[b] : 0;
					}
				}
				vertices.write[v] = to_rest.xform(vertices[v]);
				if (v < normals.size()) {
					normals.write[v] = to_rest.basis.xform(normals[v]).normalized();
				}
				if (v * 4 + 3 < tangents.size()) {
					const Vector3 t = to_rest.basis.xform(Vector3(tangents[v * 4], tangents[v * 4 + 1], tangents[v * 4 + 2])).normalized();
					tangents.write[v * 4] = t.x;
					tangents.write[v * 4 + 1] = t.y;
					tangents.write[v * 4 + 2] = t.z;
				}
			}
			arrays[Mesh::ARRAY_VERTEX] = vertices;
			arrays[Mesh::ARRAY_NORMAL] = normals;
			if (!tangents.is_empty()) {
				arrays[Mesh::ARRAY_TANGENT] = tangents;
			}
			arrays[Mesh::ARRAY_BONES] = bones;

			// Material: by the FBX material's name, else by surface order.
			String material_id;
			const Ref<Material> source_material = source_mesh->get_surface_material(s);
			if (source_material.is_valid() && material_by_slot.has(source_material->get_name())) {
				material_id = material_by_slot[source_material->get_name()];
			} else if (material_by_slot.has(source_mesh->get_surface_name(s))) {
				material_id = material_by_slot[source_mesh->get_surface_name(s)];
			} else if (material_by_index.has(s)) {
				material_id = material_by_index[s];
			}
			Ref<Material> material = material_id.is_empty() ? source_material : _material(p_ctx, material_id, source_mesh->get_surface_name(s));
			mesh->add_surface(source_mesh->get_surface_primitive_type(s), arrays, TypedArray<Array>(), Dictionary(), material,
					source_mesh->get_surface_name(s), format & (Mesh::ARRAY_FLAG_USE_8_BONE_WEIGHTS));
		}

		ImporterMeshInstance3D *instance = memnew(ImporterMeshInstance3D);
		instance->set_name(source->get_name());
		instance->set_mesh(mesh);
		instance->set_skin(p_ctx.skin);
		instance->set_skeleton_path(NodePath(".."));
		p_ctx.skeleton->add_child(instance, true);
		instance->set_owner(p_ctx.skeleton->get_owner());
	}
	if (worst_rest_mismatch > 0.01) {
		WARN_PRINT(vformat("MetaHuman: the clothing's skeleton differs from the DNA's by up to %.3f m at rest; it may not sit on the body.", worst_rest_mismatch));
	}
	print_verbose(vformat("MetaHuman: clothing '%s': %d meshes, skeletons agree within %.4f m.", path, instances.size(), worst_rest_mismatch));
	memdelete(root);
}
#endif // MODULE_FBX_ENABLED

String _manifest_dna_path(const Context &p_ctx, const String &p_role) {
	const Dictionary dna = p_ctx.manifest.get("dna", Dictionary());
	const String relative = dna.get(p_role, String(p_role + ".dna"));
	return p_ctx.folder.path_join(relative);
}

} // namespace

void EditorSceneFormatImporterMetaHuman::get_extensions(List<String> *r_extensions) const {
	r_extensions->push_back("dna");
}

void EditorSceneFormatImporterMetaHuman::get_import_options(const String &p_path, List<ResourceImporter::ImportOption> *r_options) {
	if (!p_path.is_empty() && p_path.get_extension().to_lower() != "dna") {
		return;
	}
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/include_body"), true));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/include_clothing"), true));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/hide_skin_under_clothing"), true));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/lods/face_lod_count", PROPERTY_HINT_RANGE, "1,8,1"), 8));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/lods/body_lod_count", PROPERTY_HINT_RANGE, "1,4,1"), 4));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::FLOAT, "metahuman/lods/distance_scale", PROPERTY_HINT_RANGE, "0.1,10,0.01"), 1.0));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/materials/subsurface_scattering"), true));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/materials/eye_scatter"), true));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::FLOAT, "metahuman/materials/skin_detail_size", PROPERTY_HINT_RANGE, "0.002,0.05,0.0005,suffix:m"), 0.012));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::STRING, "metahuman/materials/wrinkle_masks", PROPERTY_HINT_DIR), "res://metahuman_wrinkle_masks"));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/materials/region_pores"), true));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/hair/scalp", PROPERTY_HINT_ENUM, "None,Shell,Strands", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_UPDATE_ALL_IF_MODIFIED), SCALP_STRANDS));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::FLOAT, "metahuman/hair/scalp_strand_fraction", PROPERTY_HINT_RANGE, "0.02,1,0.01"), 0.4));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/hair/scalp_strand_points", PROPERTY_HINT_RANGE, "4,64,1"), 10));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::FLOAT, "metahuman/hair/scalp_strand_distance", PROPERTY_HINT_RANGE, "0.5,20,0.1,suffix:m"), 6.0));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/hair/scalp_strand_coverage", PROPERTY_HINT_ENUM, "Solid,Hashed (needs TAA)"), SCALP_COVERAGE_SOLID));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/hair/dynamic"), true));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/hair/guide_points", PROPERTY_HINT_RANGE, "4,64,1"), 16));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/hair/strand_pass", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_UPDATE_ALL_IF_MODIFIED), false));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/hair/scalp_ribbons", PROPERTY_HINT_ENUM, "All Steps,Far Step Only,None"), SCALP_RIBBONS_ALL));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/hair/density_shadow"), true));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/hair/skin_occlusion"), true));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::FLOAT, "metahuman/hair/skin_occlusion_density", PROPERTY_HINT_RANGE, "0,10,0.1"), 3.0));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::FLOAT, "metahuman/hair/skin_occlusion_light", PROPERTY_HINT_RANGE, "0,1,0.01"), 0.7));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/hair/scalp_mask"), true));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/hair/eyebrows", PROPERTY_HINT_ENUM, "None,Strands"), STRANDS_ON));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/hair/eyelashes", PROPERTY_HINT_ENUM, "DNA Cards,Strands"), EYELASHES_STRANDS));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/hair/beard", PROPERTY_HINT_ENUM, "None,Strands"), STRANDS_ON));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/hair/fuzz", PROPERTY_HINT_ENUM, "None,Strands"), STRANDS_NONE));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::FLOAT, "metahuman/hair/strand_fraction", PROPERTY_HINT_RANGE, "0.05,1,0.01"), 1.0));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::FLOAT, "metahuman/hair/shell_voxel_size_mm", PROPERTY_HINT_RANGE, "1,10,0.1"), 3.0));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/hair/shell_triangles", PROPERTY_HINT_RANGE, "500,100000,100"), 8000));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/textures/configure_import"), true));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::INT, "metahuman/textures/max_size", PROPERTY_HINT_ENUM, "No Limit:0,512:512,1024:1024,2048:2048,4096:4096,8192:8192"), 2048));
	r_options->push_back(ResourceImporter::ImportOption(PropertyInfo(Variant::BOOL, "metahuman/textures/high_quality_color"), true));
}

Variant EditorSceneFormatImporterMetaHuman::get_option_visibility(const String &p_path, const String &p_scene_import_type, const String &p_option, const HashMap<StringName, Variant> &p_options) {
	if (p_option == "metahuman/hair/scalp_ribbons") {
		// Ribbons are left out only for strand hair that the strand pass draws.
		const HashMap<StringName, Variant>::ConstIterator pass = p_options.find("metahuman/hair/strand_pass");
		const HashMap<StringName, Variant>::ConstIterator scalp = p_options.find("metahuman/hair/scalp");
		return pass && bool(pass->value) && (!scalp || int(scalp->value) == SCALP_STRANDS);
	}
	return true;
}

Node *EditorSceneFormatImporterMetaHuman::import_scene(const String &p_path, uint32_t p_flags, const HashMap<StringName, Variant> &p_options, List<String> *r_missing_deps, Error *r_err) {
	Context ctx;
	ctx.folder = p_path.get_base_dir();
	ctx.options = p_options;
	ctx.flags = p_flags;

	const Variant manifest = _load_json(ctx.folder.path_join("CharacterAssemblyManifest.json"));
	if (manifest.get_type() == Variant::DICTIONARY) {
		ctx.manifest = manifest;
		const Array materials = ctx.manifest.get("materials", Array());
		for (int i = 0; i < materials.size(); i++) {
			const Dictionary material = materials[i];
			ctx.material_defs.insert(material.get("name", ""), material);
			ctx.material_by_slot.insert(material.get("slot", ""), material.get("name", ""));
		}
	}

	// Which rigs this file brings in.
	const String file = p_path.get_file().to_lower();
	const String body_path = _manifest_dna_path(ctx, "body");
	const bool is_body = p_path.simplify_path() == body_path.simplify_path() || (file == "body.dna" && manifest.get_type() != Variant::DICTIONARY);
	const bool want_face = !is_body;
	const bool want_body = is_body || (ctx.option("metahuman/include_body", true) && FileAccess::exists(body_path));

	LoadedDNA body_dna;
	LoadedDNA face_dna;
	if (want_body && !_load_dna(is_body ? p_path : body_path, body_dna)) {
		if (r_err) {
			*r_err = ERR_FILE_CORRUPT;
		}
		return nullptr;
	}
	if (want_face && !_load_dna(p_path, face_dna)) {
		if (r_err) {
			*r_err = ERR_FILE_CORRUPT;
		}
		return nullptr;
	}

	Node3D *root = memnew(Node3D);
	root->set_name(String(ctx.manifest.get("name", p_path.get_file().get_basename())).validate_node_name());
	ctx.skeleton = memnew(Skeleton3D);
	ctx.skeleton->set_name("Skeleton3D");
	root->add_child(ctx.skeleton, true);
	ctx.skeleton->set_owner(root);

	// The body first: its joints own every transform the two rigs share.
	if (want_body) {
		_add_joints(ctx, body_dna);
	}
	if (want_face) {
		_add_joints(ctx, face_dna);
	}
	_finish_skeleton(ctx);

	if (want_body) {
		_add_dna_meshes(ctx, body_dna, "body", BODY_LOD_DISTANCES, (int)std::size(BODY_LOD_DISTANCES), ctx.option("metahuman/lods/body_lod_count", 4));
	}
	Vector<GroomSource> grooms;
	if (want_face) {
		grooms = _groom_sources(ctx);
		for (const GroomSource &groom : grooms) {
			if (groom.kind == MetaHumanHair::GROOM_EYELASHES && ctx.option("metahuman/hair/eyelashes", (int)EYELASHES_STRANDS) == EYELASHES_STRANDS) {
				ctx.groom_eyelashes = true;
			}
		}
		_add_dna_meshes(ctx, face_dna, "head", FACE_LOD_DISTANCES, (int)std::size(FACE_LOD_DISTANCES), ctx.option("metahuman/lods/face_lod_count", 8));
	}

#ifdef MODULE_FBX_ENABLED
	if (want_body && ctx.option("metahuman/include_clothing", true)) {
		const Array components = ctx.manifest.get("components", Array());
		for (int i = 0; i < components.size(); i++) {
			const Dictionary component = components[i];
			if (String(component.get("type", "")) == "fbx" && String(component.get("role", "")) == "clothing") {
				_add_clothing(ctx, component);
			}
		}
	}
#endif
	// After the clothing, which the hair's colliders are fitted to as well as the body.
	if (want_face) {
		_add_grooms(ctx, grooms);
		_add_hair_shadows(ctx, grooms);
		// Real strands, over the ribbons made above (opt-in).
		if (ctx.option("metahuman/hair/strand_pass", false)) {
			MetaHumanStrandImport::FaceGroom face;
			face.surface = &ctx.head_surface;
			const PackedVector3Array head_vertices = ctx.head_arrays.is_empty() ? PackedVector3Array() : PackedVector3Array(ctx.head_arrays[Mesh::ARRAY_VERTEX]);
			AABB head_bounds;
			for (int i = 0; i < head_vertices.size(); i++) {
				if (i == 0) {
					head_bounds.position = head_vertices[i];
				} else {
					head_bounds.expand_to(head_vertices[i]);
				}
			}
			face.head_center = head_bounds.get_center();
			const float distance_scale = ctx.option("metahuman/lods/distance_scale", 1.0f);
			for (const GroomSource &source : grooms) {
				if (source.kind != MetaHumanHair::GROOM_SCALP) {
					const bool fuzz = source.kind == MetaHumanHair::GROOM_FUZZ;
					face.visible_distance = (fuzz ? FUZZ_DISTANCE : FACE_LOD_DISTANCES[3]) * distance_scale;
					face.visible_margin = fuzz ? FUZZ_FADE * distance_scale : 0.0f;
					if (!ctx.head_surface.is_empty() && !ctx.head_occluder.is_null()) {
						MetaHumanStrandImport::add(ctx.skeleton, source.path, source.get_hair_width(), ctx.head_occluder, OCCLUDER_SCALE, NodePath(), &face);
					}
				} else {
					// The groom's simulator, if _add_grooms() made one: it joins the skeleton later.
					const String simulator_name = source.path.get_file().get_basename().capitalize().replace(" ", "") + "Simulator";
					NodePath simulator;
					for (const Node *modifier : ctx.pending_modifiers) {
						if (modifier->get_name() == StringName(simulator_name)) {
							simulator = NodePath("../" + simulator_name);
						}
					}
					MetaHumanStrandImport::add(ctx.skeleton, source.path, source.get_hair_width(), ctx.head_occluder, OCCLUDER_SCALE, simulator, nullptr, ctx.strand_materials.has(source.path) ? ctx.strand_materials[source.path] : Ref<ShaderMaterial>());
				}
			}
		}
	}

	MetaHumanRig *rig = memnew(MetaHumanRig);
	rig->set_name("MetaHumanRig");
	const float distance_scale = ctx.option("metahuman/lods/distance_scale", 1.0f);
	if (want_body) {
		rig->set_body_dna(body_dna.runtime);
		PackedFloat32Array distances;
		for (float d : BODY_LOD_DISTANCES) {
			distances.push_back(d * distance_scale);
		}
		rig->set_body_lod_distances(distances);
	}
	if (want_face) {
		rig->set_face_dna(face_dna.runtime);
		PackedFloat32Array distances;
		for (float d : FACE_LOD_DISTANCES) {
			distances.push_back(d * distance_scale);
		}
		rig->set_face_lod_distances(distances);
	}
	ctx.skeleton->add_child(rig, true);
	rig->set_owner(root);
	for (Node *modifier : ctx.pending_modifiers) {
		ctx.skeleton->add_child(modifier, true);
		modifier->set_owner(root);
	}

	if (r_err) {
		*r_err = OK;
	}
	return root;
}
