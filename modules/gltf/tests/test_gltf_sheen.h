/**************************************************************************/
/*  test_gltf_sheen.h                                                     */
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

static Ref<StandardMaterial3D> sheen_material_of(Node *p_scene, const String &p_node_name) {
	MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(p_scene->find_child(p_node_name, true, true));
	REQUIRE_MESSAGE(mesh != nullptr, vformat("Mesh '%s' not found.", p_node_name));
	Ref<StandardMaterial3D> material = mesh->get_active_material(0);
	REQUIRE(material.is_valid());
	return material;
}

static Color sheen_texel(const Ref<StandardMaterial3D> &p_material, int p_x, int p_y) {
	Ref<Texture2D> texture = p_material->get_texture(BaseMaterial3D::TEXTURE_SHEEN);
	REQUIRE(texture.is_valid());
	Ref<Image> image = texture->get_image()->duplicate();
	if (image->is_compressed()) {
		image->decompress();
	}
	image->convert(Image::FORMAT_RGBA8);
	return image->get_pixel(p_x, p_y);
}

#define SHEEN_BYTE(m_value) int(Math::round((m_value) * 255.0f))

TEST_CASE("[SceneTree][Node] GLTF KHR_materials_sheen factors and textures") {
	init("gltf_sheen", "res://");
	Node *loaded = gltf_import("res://sheen.gltf");
	REQUIRE_MESSAGE(loaded != nullptr, "Failed to load glTF.");

	SUBCASE("Factors, the colour linear") {
		Ref<StandardMaterial3D> mat = sheen_material_of(loaded, "Factors");
		CHECK(mat->get_feature(BaseMaterial3D::FEATURE_SHEEN));
		CHECK(mat->get_sheen() == doctest::Approx(1.0f));
		CHECK(mat->get_sheen_color().srgb_to_linear().r == doctest::Approx(0.5f).epsilon(0.001));
		CHECK(mat->get_sheen_color().srgb_to_linear().g == doctest::Approx(0.25f).epsilon(0.001));
		CHECK(mat->get_sheen_color().srgb_to_linear().b == doctest::Approx(1.0f).epsilon(0.001));
		CHECK(mat->get_sheen_roughness() == doctest::Approx(0.3f));
		CHECK(mat->get_texture(BaseMaterial3D::TEXTURE_SHEEN).is_null());
	}

	SUBCASE("A black colour leaves the sheen off") {
		CHECK_FALSE(sheen_material_of(loaded, "BlackIsOff")->get_feature(BaseMaterial3D::FEATURE_SHEEN));
	}

	SUBCASE("One image for both textures is used as it is") {
		const Color c = sheen_texel(sheen_material_of(loaded, "Shared"), 1, 2);
		CHECK(SHEEN_BYTE(c.r) == 200);
		CHECK(SHEEN_BYTE(c.g) == 110);
		CHECK(SHEEN_BYTE(c.a) == 160);
	}

	SUBCASE("Separate images are packed, RGB from the colour and A from the roughness") {
		const Color c = sheen_texel(sheen_material_of(loaded, "Separate"), 2, 1);
		CHECK(SHEEN_BYTE(c.r) == 110);
		CHECK(SHEEN_BYTE(c.g) == 70);
		CHECK(SHEEN_BYTE(c.a) == 180);
	}

	SUBCASE("A roughness texture alone leaves the colour alone") {
		const Color c = sheen_texel(sheen_material_of(loaded, "RoughnessTextureOnly"), 3, 0);
		CHECK(SHEEN_BYTE(c.r) == 255);
		CHECK(SHEEN_BYTE(c.a) == 220);
	}

	memdelete(loaded);
}

TEST_CASE("[SceneTree][Node] GLTF sheen survives an export and import") {
	init("gltf_sheen_roundtrip");

	Ref<Image> image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
	image->fill(Color::from_rgba8(200, 100, 50, 180));
	Ref<ImageTexture> texture = ImageTexture::create_from_image(image);

	Node3D *root = memnew(Node3D);
	root->set_name("root");
	SceneTree::get_singleton()->get_root()->add_child(root);
	root->set_owner(SceneTree::get_singleton()->get_root());

	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_name("velvet_mat");
	material->set_feature(BaseMaterial3D::FEATURE_SHEEN, true);
	material->set_sheen(0.5f);
	material->set_sheen_color(Color(0.8f, 0.4f, 0.2f));
	material->set_sheen_roughness(0.25f);
	material->set_texture(BaseMaterial3D::TEXTURE_SHEEN, texture);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_name("velvet_plane");
	plane->set_material(material);
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_name("velvet");
	instance->set_mesh(plane);
	root->add_child(instance);
	instance->set_owner(SceneTree::get_singleton()->get_root());

	Node *loaded = gltf_export_then_import(root, "gltf_sheen_roundtrip");
	REQUIRE(loaded != nullptr);
	Ref<StandardMaterial3D> back = sheen_material_of(loaded, "velvet");
	CHECK(back->get_feature(BaseMaterial3D::FEATURE_SHEEN));
	// The amount is folded into the colour factor, which is linear.
	const Color expected = material->get_sheen_color().srgb_to_linear() * 0.5f;
	const Color got = back->get_sheen_color().srgb_to_linear() * back->get_sheen();
	CHECK(got.r == doctest::Approx(expected.r).epsilon(0.001));
	CHECK(got.g == doctest::Approx(expected.g).epsilon(0.001));
	CHECK(got.b == doctest::Approx(expected.b).epsilon(0.001));
	CHECK(back->get_sheen_roughness() == doctest::Approx(0.25f));
	const Color c = sheen_texel(back, 0, 0);
	CHECK(SHEEN_BYTE(c.r) == 200);
	CHECK(SHEEN_BYTE(c.a) == 180);

	memdelete(loaded);
	memdelete(root);
}

#undef SHEEN_BYTE

} // namespace TestGltf

#endif // TOOLS_ENABLED
