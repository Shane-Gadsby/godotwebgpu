/**************************************************************************/
/*  test_gltf_clearcoat.h                                                 */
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

#pragma once

#include "test_gltf.h"

#ifdef TOOLS_ENABLED

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"

namespace TestGltf {

static Ref<StandardMaterial3D> material_of(Node *p_scene, const String &p_node_name) {
	MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(p_scene->find_child(p_node_name, true, true));
	CHECK_MESSAGE(mesh != nullptr, vformat("Mesh '%s' not found.", p_node_name));
	if (mesh == nullptr) {
		return Ref<StandardMaterial3D>();
	}
	Ref<StandardMaterial3D> material = mesh->get_active_material(0);
	CHECK_MESSAGE(material.is_valid(), vformat("Material of '%s' not found.", p_node_name));
	return material;
}

// One 8 bit channel (0 R, 1 G, 2 B, 3 A) of a texture's top mip level.
static int texel(const Ref<Texture2D> &p_texture, int p_x, int p_y, int p_channel) {
	CHECK_MESSAGE(p_texture.is_valid(), "Texture missing.");
	if (p_texture.is_null()) {
		return -1;
	}
	Ref<Image> image = p_texture->get_image();
	CHECK_MESSAGE(image.is_valid(), "Texture has no image.");
	if (image.is_null()) {
		return -1;
	}
	image = image->duplicate();
	if (image->is_compressed()) {
		image->decompress();
	}
	image->convert(Image::FORMAT_RGBA8);
	const Color c = image->get_pixel(p_x, p_y);
	return int(Math::round(c[p_channel] * 255.0f));
}

static HashMap<StringName, Variant> transmission_option(GLTFDocument::TransmissionMode p_mode) {
	HashMap<StringName, Variant> options;
	options["gltf/transmission_mode"] = (int)p_mode;
	return options;
}

TEST_CASE("[SceneTree][Node] GLTF KHR_materials_clearcoat factors and textures") {
	init("gltf_clearcoat", "res://");
	Node *loaded = gltf_import("res://material_extensions.gltf");
	REQUIRE_MESSAGE(loaded != nullptr, "Failed to load glTF.");

	SUBCASE("Factors only") {
		Ref<StandardMaterial3D> mat = material_of(loaded, "Factors");
		CHECK(mat->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT));
		CHECK(mat->get_clearcoat() == doctest::Approx(0.8f));
		CHECK(mat->get_clearcoat_roughness() == doctest::Approx(0.3f));
		CHECK(mat->get_texture(BaseMaterial3D::TEXTURE_CLEARCOAT).is_null());
	}

	SUBCASE("A factor of zero leaves the clear coat off") {
		Ref<StandardMaterial3D> mat = material_of(loaded, "CoatOff");
		CHECK_FALSE(mat->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT));
	}

	SUBCASE("One image for both textures is used as it is") {
		Ref<StandardMaterial3D> mat = material_of(loaded, "Shared");
		CHECK(mat->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT));
		Ref<Texture2D> texture = mat->get_texture(BaseMaterial3D::TEXTURE_CLEARCOAT);
		REQUIRE(texture.is_valid());
		// coat.png: R = 10 + 50x, G = 20 + 50y.
		CHECK(texel(texture, 1, 2, 0) == 60);
		CHECK(texel(texture, 1, 2, 1) == 120);
	}

	SUBCASE("Separate images are packed, R from the coat and G from the roughness") {
		Ref<StandardMaterial3D> mat = material_of(loaded, "Separate");
		CHECK(mat->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT));
		Ref<Texture2D> texture = mat->get_texture(BaseMaterial3D::TEXTURE_CLEARCOAT);
		REQUIRE(texture.is_valid());
		// coat.png R = 10 + 50x, rough.png G = 100 + 40x.
		CHECK(texel(texture, 0, 0, 0) == 10);
		CHECK(texel(texture, 3, 3, 0) == 160);
		CHECK(texel(texture, 0, 0, 1) == 100);
		CHECK(texel(texture, 3, 3, 1) == 220);
	}

	SUBCASE("A coat texture alone leaves the roughness alone") {
		Ref<StandardMaterial3D> mat = material_of(loaded, "CoatTextureOnly");
		Ref<Texture2D> texture = mat->get_texture(BaseMaterial3D::TEXTURE_CLEARCOAT);
		REQUIRE(texture.is_valid());
		CHECK(texel(texture, 2, 1, 0) == 110);
		// coat.png's own green channel must not scale the roughness.
		CHECK(texel(texture, 2, 1, 1) == 255);
	}

	SUBCASE("Extensions Godot cannot represent load without a clear coat") {
		Ref<StandardMaterial3D> mat = material_of(loaded, "Unsupported");
		CHECK_FALSE(mat->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT));
	}

	memdelete(loaded);
}

TEST_CASE("[SceneTree][Node] GLTF KHR_materials_specular and KHR_materials_ior") {
	init("gltf_clearcoat", "res://");
	Node *loaded = gltf_import("res://material_extensions.gltf");
	REQUIRE_MESSAGE(loaded != nullptr, "Failed to load glTF.");

	// metallic_specular 0.5 is F0 0.04 (ior 1.5), and F0 is 0.08 * metallic_specular.
	CHECK(material_of(loaded, "Ior15")->get_specular() == doctest::Approx(0.5f));
	CHECK(material_of(loaded, "Ior10")->get_specular() == doctest::Approx(0.0f));
	// ior 2.0 is F0 0.111, which is more than Godot can say.
	CHECK(material_of(loaded, "Ior20")->get_specular() == doctest::Approx(1.0f));
	CHECK(material_of(loaded, "SpecularHalf")->get_specular() == doctest::Approx(0.25f));
	// A grey specular colour only scales F0.
	CHECK(material_of(loaded, "SpecularGrey")->get_specular() == doctest::Approx(0.25f));
	// Without either extension the default stays.
	CHECK(material_of(loaded, "SpecularNone")->get_specular() == doctest::Approx(0.5f));

	memdelete(loaded);
}

TEST_CASE("[SceneTree][Node] GLTF KHR_materials_anisotropy") {
	init("gltf_clearcoat", "res://");
	Node *loaded = gltf_import("res://material_extensions.gltf");
	REQUIRE_MESSAGE(loaded != nullptr, "Failed to load glTF.");

	SUBCASE("Strength and a texture, the strength moving from B to A") {
		Ref<StandardMaterial3D> mat = material_of(loaded, "Aniso");
		CHECK(mat->get_feature(BaseMaterial3D::FEATURE_ANISOTROPY));
		CHECK(mat->get_anisotropy() == doctest::Approx(0.6f));
		Ref<Texture2D> flowmap = mat->get_texture(BaseMaterial3D::TEXTURE_FLOWMAP);
		REQUIRE(flowmap.is_valid());
		// aniso.png: direction (255, 128), strength 200 in B.
		CHECK(texel(flowmap, 0, 0, 0) == 255);
		CHECK(texel(flowmap, 0, 0, 1) == 128);
		CHECK(texel(flowmap, 0, 0, 3) == 200);
	}

	SUBCASE("A rotation without a texture is baked into a flowmap") {
		Ref<StandardMaterial3D> mat = material_of(loaded, "AnisoRotated");
		CHECK(mat->get_feature(BaseMaterial3D::FEATURE_ANISOTROPY));
		CHECK(mat->get_anisotropy() == doctest::Approx(0.5f));
		Ref<Texture2D> flowmap = mat->get_texture(BaseMaterial3D::TEXTURE_FLOWMAP);
		REQUIRE(flowmap.is_valid());
		// A quarter turn from (1, 0) is (0, 1): R at the middle, G at the top.
		CHECK(Math::abs(texel(flowmap, 0, 0, 0) - 128) <= 1);
		CHECK(texel(flowmap, 0, 0, 1) == 255);
		CHECK(texel(flowmap, 0, 0, 3) == 255);
	}

	memdelete(loaded);
}

TEST_CASE("[SceneTree][Node] GLTF KHR_materials_transmission modes") {
	SUBCASE("Alpha is the default") {
		init("gltf_clearcoat", "res://");
		Node *loaded = gltf_import("res://material_extensions.gltf");
		REQUIRE(loaded != nullptr);
		Ref<StandardMaterial3D> glass = material_of(loaded, "Glass");
		CHECK(glass->get_albedo().a == doctest::Approx(0.2f));
		CHECK(glass->get_transparency() != BaseMaterial3D::TRANSPARENCY_DISABLED);
		CHECK_FALSE(glass->get_feature(BaseMaterial3D::FEATURE_REFRACTION));
		// alpha = base alpha * (1 - transmission).
		Ref<StandardMaterial3D> glass_alpha = material_of(loaded, "GlassAlpha");
		CHECK(glass_alpha->get_albedo().a == doctest::Approx(0.25f));
		memdelete(loaded);
	}

	SUBCASE("Alpha is premultiplied") {
		init("gltf_clearcoat", "res://");
		// The materials without the transmission, read first: both imports share the resources the first one made.
		struct Reference {
			float specular, roughness, metallic, clearcoat;
			bool has_clearcoat;
		};
		HashMap<String, Reference> reference;
		const Vector<String> glass_names = { "Glass", "GlassTinted", "GlassFull", "GlassAlpha" };
		{
			Node *ignored = gltf_import("res://material_extensions.gltf", transmission_option(GLTFDocument::TRANSMISSION_MODE_IGNORE));
			REQUIRE(ignored != nullptr);
			for (const String &name : glass_names) {
				Ref<StandardMaterial3D> m = material_of(ignored, name);
				reference[name] = { m->get_specular(), m->get_roughness(), m->get_metallic(), m->get_clearcoat(), m->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT) };
			}
			memdelete(ignored);
		}
		Node *loaded = gltf_import("res://material_extensions.gltf");
		REQUIRE(loaded != nullptr);

		// The blend keeps the background at (1 - alpha) and the reflections at full strength.
		Ref<StandardMaterial3D> glass = material_of(loaded, "Glass");
		CHECK(glass->get_blend_mode() == BaseMaterial3D::BLEND_MODE_PREMULT_ALPHA);
		CHECK(glass->get_transparency() == BaseMaterial3D::TRANSPARENCY_ALPHA);

		// t = 0.5, base color (0.8, 0.4, 0.2): alpha 0.5, linear color scaled by it.
		Ref<StandardMaterial3D> tinted = material_of(loaded, "GlassTinted");
		CHECK(tinted->get_blend_mode() == BaseMaterial3D::BLEND_MODE_PREMULT_ALPHA);
		CHECK(tinted->get_albedo().a == doctest::Approx(0.5f));
		Color linear = tinted->get_albedo().srgb_to_linear();
		CHECK(linear.r == doctest::Approx(0.4f).epsilon(0.001));
		CHECK(linear.g == doctest::Approx(0.2f).epsilon(0.001));
		CHECK(linear.b == doctest::Approx(0.1f).epsilon(0.001));

		// t = 1: only the reflections stay, so no diffuse and nothing of the background is hidden.
		Ref<StandardMaterial3D> full = material_of(loaded, "GlassFull");
		CHECK(full->get_blend_mode() == BaseMaterial3D::BLEND_MODE_PREMULT_ALPHA);
		CHECK(full->get_albedo().a == doctest::Approx(0.0f));
		linear = full->get_albedo().srgb_to_linear();
		CHECK(linear.r == doctest::Approx(0.0f));
		CHECK(linear.g == doctest::Approx(0.0f));
		CHECK(linear.b == doctest::Approx(0.0f));

		// A base alpha counts too: 0.5 * (1 - 0.5) = 0.25.
		Ref<StandardMaterial3D> glass_alpha = material_of(loaded, "GlassAlpha");
		CHECK(glass_alpha->get_blend_mode() == BaseMaterial3D::BLEND_MODE_PREMULT_ALPHA);
		CHECK(glass_alpha->get_albedo().a == doctest::Approx(0.25f));
		CHECK(glass_alpha->get_albedo().srgb_to_linear().r == doctest::Approx(0.25f).epsilon(0.001));

		// Specular, roughness, metallic and clear coat are the ones the material has without the transmission.
		for (const String &name : glass_names) {
			Ref<StandardMaterial3D> with = material_of(loaded, name);
			const Reference &without = reference[name];
			CHECK_MESSAGE(with->get_specular() == doctest::Approx(without.specular), name);
			CHECK_MESSAGE(with->get_roughness() == doctest::Approx(without.roughness), name);
			CHECK_MESSAGE(with->get_metallic() == doctest::Approx(without.metallic), name);
			CHECK_MESSAGE(with->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT) == without.has_clearcoat, name);
			CHECK_MESSAGE(with->get_clearcoat() == doctest::Approx(without.clearcoat), name);
		}
		CHECK(material_of(loaded, "GlassTinted")->get_roughness() == doctest::Approx(0.1f));

		// A base color texture without any alpha is scaled along with the color.
		Ref<StandardMaterial3D> opaque_texture = material_of(loaded, "GlassOpaqueTexture");
		CHECK(opaque_texture->get_blend_mode() == BaseMaterial3D::BLEND_MODE_PREMULT_ALPHA);
		CHECK(opaque_texture->get_albedo().a == doctest::Approx(0.5f));

		// One with alpha can't be: its alpha reaches the shader as ALPHA only, so the color would stay full
		// where the texture is clear. It keeps the alpha blend.
		Ref<StandardMaterial3D> alpha_texture = material_of(loaded, "GlassTextured");
		CHECK(alpha_texture->get_blend_mode() == BaseMaterial3D::BLEND_MODE_MIX);
		CHECK(alpha_texture->get_albedo().a == doctest::Approx(0.5f));
		CHECK(alpha_texture->get_albedo().srgb_to_linear().r == doctest::Approx(1.0f));
		CHECK(alpha_texture->get_transparency() != BaseMaterial3D::TRANSPARENCY_DISABLED);

		memdelete(loaded);
	}

	SUBCASE("Ignore") {
		init("gltf_clearcoat", "res://");
		Node *loaded = gltf_import("res://material_extensions.gltf", transmission_option(GLTFDocument::TRANSMISSION_MODE_IGNORE));
		REQUIRE(loaded != nullptr);
		Ref<StandardMaterial3D> glass = material_of(loaded, "Glass");
		CHECK(glass->get_albedo().a == doctest::Approx(1.0f));
		CHECK(glass->get_transparency() == BaseMaterial3D::TRANSPARENCY_DISABLED);
		CHECK(glass->get_blend_mode() == BaseMaterial3D::BLEND_MODE_MIX);
		CHECK_FALSE(glass->get_feature(BaseMaterial3D::FEATURE_REFRACTION));
		memdelete(loaded);
	}

	SUBCASE("Refraction") {
		init("gltf_clearcoat", "res://");
		Node *loaded = gltf_import("res://material_extensions.gltf", transmission_option(GLTFDocument::TRANSMISSION_MODE_REFRACTION));
		REQUIRE(loaded != nullptr);
		Ref<StandardMaterial3D> glass = material_of(loaded, "Glass");
		CHECK(glass->get_feature(BaseMaterial3D::FEATURE_REFRACTION));
		CHECK(glass->get_albedo().a == doctest::Approx(0.2f));
		// Refraction takes its amount from the alpha, so it keeps the plain blend.
		CHECK(glass->get_blend_mode() == BaseMaterial3D::BLEND_MODE_MIX);
		memdelete(loaded);
	}
}

TEST_CASE("[SceneTree][Node] GLTF premultiplied transmission goes back to its factor on export") {
	init("gltf_clearcoat", "res://");
	Node *loaded = gltf_import("res://material_extensions.gltf");
	REQUIRE(loaded != nullptr);

	// Edit one imported material, as a user would.
	Ref<StandardMaterial3D> edited = material_of(loaded, "GlassTinted");
	edited->set_albedo(Color(0.5f, 0.5f, 0.5f, 0.7f));

	Node *back = gltf_export_then_import(loaded, "gltf_transmission_roundtrip");
	REQUIRE(back != nullptr);

	// The file holds the glTF values: the base color as it was and the factor, not the premultiplied color.
	Ref<FileAccess> file = FileAccess::open(TestUtils::get_temp_path("gltf_transmission_roundtrip") + ".gltf", FileAccess::READ);
	REQUIRE(file.is_valid());
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(file->get_as_text()) == OK);
	const Dictionary root = json->get_data();
	const Array materials = root["materials"];
	auto find_material = [&](const String &p_name) {
		for (int i = 0; i < materials.size(); i++) {
			const Dictionary m = materials[i];
			// The names are made unique against the nodes', so "Glass" is written as "Glass2".
			if (String(m.get("name", "")).rstrip("0123456789") == p_name) {
				return m;
			}
		}
		CHECK_MESSAGE(false, vformat("Material '%s' not written.", p_name));
		return Dictionary();
	};
	auto transmission_of = [](const Dictionary &p_material) {
		const Dictionary extensions = p_material.get("extensions", Dictionary());
		const Dictionary transmission = extensions.get("KHR_materials_transmission", Dictionary());
		return float(transmission.get("transmissionFactor", -1.0f));
	};
	auto base_color_of = [](const Dictionary &p_material) {
		const Dictionary pbr = p_material["pbrMetallicRoughness"];
		const Array factor = pbr["baseColorFactor"];
		return Color(factor[0], factor[1], factor[2], factor[3]);
	};

	Dictionary glass = find_material("Glass");
	CHECK(transmission_of(glass) == doctest::Approx(0.8f));
	CHECK(base_color_of(glass).is_equal_approx(Color(1, 1, 1, 1)));

	Dictionary full = find_material("GlassFull");
	CHECK(transmission_of(full) == doctest::Approx(1.0f));
	// A transmission of 1 leaves nothing of the color in the premultiplied material, but the glTF still has it.
	const Color full_color = base_color_of(full);
	CHECK(full_color.r == doctest::Approx(0.8f).epsilon(0.001));
	CHECK(full_color.g == doctest::Approx(0.4f).epsilon(0.001));
	CHECK(full_color.b == doctest::Approx(0.2f).epsilon(0.001));
	CHECK(full_color.a == doctest::Approx(1.0f));

	Dictionary glass_alpha = find_material("GlassAlpha");
	CHECK(transmission_of(glass_alpha) == doctest::Approx(0.5f));
	CHECK(base_color_of(glass_alpha).a == doctest::Approx(0.5f));

	// An edited material no longer matches what the import made, so it is written as the plain color it is now:
	// straight alpha, no transmission.
	Dictionary tinted = find_material("GlassTinted");
	CHECK(transmission_of(tinted) == doctest::Approx(-1.0f));
	const Color tinted_color = base_color_of(tinted);
	CHECK(tinted_color.a == doctest::Approx(0.7f));
	// (The file holds linear colors, and the color is divided by the alpha in linear light.)
	CHECK(tinted_color.r == doctest::Approx(Color(0.5f, 0.5f, 0.5f).srgb_to_linear().r / 0.7f).epsilon(0.001));

	// Reading it back gives the same materials.
	Ref<StandardMaterial3D> full_back = material_of(back, "GlassFull");
	CHECK(full_back->get_blend_mode() == BaseMaterial3D::BLEND_MODE_PREMULT_ALPHA);
	CHECK(full_back->get_albedo().a == doctest::Approx(0.0f));
	Ref<StandardMaterial3D> glass_back = material_of(back, "Glass");
	CHECK(glass_back->get_albedo().a == doctest::Approx(0.2f));
	CHECK(glass_back->get_albedo().srgb_to_linear().r == doctest::Approx(0.2f).epsilon(0.001));
	Ref<StandardMaterial3D> alpha_back = material_of(back, "GlassAlpha");
	CHECK(alpha_back->get_albedo().a == doctest::Approx(0.25f));

	memdelete(loaded);
	memdelete(back);
}

TEST_CASE("[SceneTree][Node] GLTF clear coat, specular, anisotropy and transmission survive an export and import") {
	init("gltf_clearcoat_roundtrip");

	// A clear coat texture: R is the amount, G the roughness.
	Ref<Image> coat_image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
	for (int y = 0; y < 4; y++) {
		for (int x = 0; x < 4; x++) {
			coat_image->set_pixel(x, y, Color::from_rgba8(10 + x * 50, 20 + y * 50, 77, 255));
		}
	}
	Ref<ImageTexture> coat_texture = ImageTexture::create_from_image(coat_image);

	// A flowmap: direction in RG, strength in A.
	Ref<Image> flow_image = Image::create_empty(2, 2, false, Image::FORMAT_RGBA8);
	flow_image->fill(Color::from_rgba8(200, 100, 0, 180));
	Ref<ImageTexture> flow_texture = ImageTexture::create_from_image(flow_image);

	Node3D *root = memnew(Node3D);
	root->set_name("root");
	SceneTree::get_singleton()->get_root()->add_child(root);
	root->set_owner(SceneTree::get_singleton()->get_root());

	auto add_mesh = [&](const String &p_name, const Ref<StandardMaterial3D> &p_material) {
		Ref<PlaneMesh> plane;
		plane.instantiate();
		plane->set_name(p_name + "_plane");
		plane->set_material(p_material);
		MeshInstance3D *instance = memnew(MeshInstance3D);
		instance->set_name(p_name);
		instance->set_mesh(plane);
		root->add_child(instance);
		instance->set_owner(SceneTree::get_singleton()->get_root());
	};
	auto make_material = [](const String &p_name) {
		Ref<StandardMaterial3D> material;
		material.instantiate();
		material->set_name(p_name);
		return material;
	};

	Ref<StandardMaterial3D> coat = make_material("coat_mat");
	coat->set_feature(BaseMaterial3D::FEATURE_CLEARCOAT, true);
	coat->set_clearcoat(0.7f);
	coat->set_clearcoat_roughness(0.25f);
	coat->set_texture(BaseMaterial3D::TEXTURE_CLEARCOAT, coat_texture);
	Ref<Image> coat_normal = Image::create_empty(4, 4, false, Image::FORMAT_RGB8);
	coat_normal->fill(Color::from_rgba8(180, 100, 255));
	coat->set_feature(BaseMaterial3D::FEATURE_CLEARCOAT_NORMAL_MAPPING, true);
	coat->set_clearcoat_normal_scale(0.6f);
	coat->set_texture(BaseMaterial3D::TEXTURE_CLEARCOAT_NORMAL, ImageTexture::create_from_image(coat_normal));
	add_mesh("coat", coat);

	Ref<StandardMaterial3D> specular_low = make_material("specular_low_mat");
	specular_low->set_specular(0.3f);
	add_mesh("specular_low", specular_low);

	Ref<StandardMaterial3D> specular_high = make_material("specular_high_mat");
	specular_high->set_specular(0.8f);
	add_mesh("specular_high", specular_high);

	Ref<StandardMaterial3D> aniso = make_material("aniso_mat");
	aniso->set_feature(BaseMaterial3D::FEATURE_ANISOTROPY, true);
	aniso->set_anisotropy(0.4f);
	aniso->set_texture(BaseMaterial3D::TEXTURE_FLOWMAP, flow_texture);
	add_mesh("aniso", aniso);

	Ref<StandardMaterial3D> aniso_negative = make_material("aniso_negative_mat");
	aniso_negative->set_feature(BaseMaterial3D::FEATURE_ANISOTROPY, true);
	aniso_negative->set_anisotropy(-0.5f);
	add_mesh("aniso_negative", aniso_negative);

	Ref<StandardMaterial3D> refraction = make_material("refraction_mat");
	refraction->set_feature(BaseMaterial3D::FEATURE_REFRACTION, true);
	refraction->set_albedo(Color(1, 1, 1, 0.6f));
	add_mesh("refraction", refraction);

	Ref<StandardMaterial3D> plain = make_material("plain_mat");
	add_mesh("plain", plain);

	// The transmission arrives in the default mode, alpha.
	Node *loaded = gltf_export_then_import(root, "gltf_clearcoat_roundtrip");
	REQUIRE(loaded != nullptr);

	Ref<StandardMaterial3D> coat_back = material_of(loaded, "coat");
	CHECK(coat_back->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT));
	CHECK(coat_back->get_clearcoat() == doctest::Approx(0.7f));
	CHECK(coat_back->get_clearcoat_roughness() == doctest::Approx(0.25f));
	Ref<Texture2D> coat_texture_back = coat_back->get_texture(BaseMaterial3D::TEXTURE_CLEARCOAT);
	REQUIRE(coat_texture_back.is_valid());
	CHECK(texel(coat_texture_back, 1, 2, 0) == 60);
	CHECK(texel(coat_texture_back, 1, 2, 1) == 120);
	CHECK(coat_back->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT_NORMAL_MAPPING));
	CHECK(coat_back->get_clearcoat_normal_scale() == doctest::Approx(0.6f));
	Ref<Texture2D> coat_normal_back = coat_back->get_texture(BaseMaterial3D::TEXTURE_CLEARCOAT_NORMAL);
	REQUIRE(coat_normal_back.is_valid());
	CHECK(texel(coat_normal_back, 1, 2, 0) == 180);
	CHECK(texel(coat_normal_back, 1, 2, 1) == 100);

	CHECK(material_of(loaded, "specular_low")->get_specular() == doctest::Approx(0.3f).epsilon(0.001));
	CHECK(material_of(loaded, "specular_high")->get_specular() == doctest::Approx(0.8f).epsilon(0.001));
	// Nothing written for what stays at its default.
	Ref<StandardMaterial3D> plain_back = material_of(loaded, "plain");
	CHECK(plain_back->get_specular() == doctest::Approx(0.5f));
	CHECK_FALSE(plain_back->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT));
	CHECK_FALSE(plain_back->get_feature(BaseMaterial3D::FEATURE_ANISOTROPY));

	Ref<StandardMaterial3D> aniso_back = material_of(loaded, "aniso");
	CHECK(aniso_back->get_feature(BaseMaterial3D::FEATURE_ANISOTROPY));
	CHECK(aniso_back->get_anisotropy() == doctest::Approx(0.4f));
	Ref<Texture2D> flow_back = aniso_back->get_texture(BaseMaterial3D::TEXTURE_FLOWMAP);
	REQUIRE(flow_back.is_valid());
	CHECK(texel(flow_back, 0, 0, 0) == 200);
	CHECK(texel(flow_back, 0, 0, 1) == 100);
	CHECK(texel(flow_back, 0, 0, 3) == 180);

	// A negative anisotropy is the same highlight turned a quarter: strength 0.5, rotated.
	Ref<StandardMaterial3D> negative_back = material_of(loaded, "aniso_negative");
	CHECK(negative_back->get_feature(BaseMaterial3D::FEATURE_ANISOTROPY));
	CHECK(negative_back->get_anisotropy() == doctest::Approx(0.5f));
	CHECK(negative_back->get_texture(BaseMaterial3D::TEXTURE_FLOWMAP).is_valid());

	// Refraction writes its opacity as the transmission, and alpha mode reads it back.
	Ref<StandardMaterial3D> refraction_back = material_of(loaded, "refraction");
	CHECK(refraction_back->get_albedo().a == doctest::Approx(0.6f));
	CHECK(refraction_back->get_transparency() != BaseMaterial3D::TRANSPARENCY_DISABLED);
	memdelete(loaded);

	// And as refraction when asked for.
	loaded = gltf_export_then_import(root, "gltf_clearcoat_roundtrip", transmission_option(GLTFDocument::TRANSMISSION_MODE_REFRACTION));
	REQUIRE(loaded != nullptr);
	CHECK(material_of(loaded, "refraction")->get_feature(BaseMaterial3D::FEATURE_REFRACTION));
	memdelete(loaded);

	memdelete(root);
}

} // namespace TestGltf

#endif // TOOLS_ENABLED
