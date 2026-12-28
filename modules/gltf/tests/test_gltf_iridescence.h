/**************************************************************************/
/*  test_gltf_iridescence.h                                               */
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

static Ref<StandardMaterial3D> film_material_of(Node *p_scene, const String &p_node_name) {
	MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(p_scene->find_child(p_node_name, true, true));
	REQUIRE_MESSAGE(mesh != nullptr, vformat("Mesh '%s' not found.", p_node_name));
	Ref<StandardMaterial3D> material = mesh->get_active_material(0);
	REQUIRE(material.is_valid());
	return material;
}

// The enum values by number, and the properties by name, so that an editor without them runs and fails rather than not compile.
static Color film_texel(const Ref<StandardMaterial3D> &p_material, const String &p_property, int p_x, int p_y) {
	Ref<Texture2D> texture = p_material->get(p_property);
	REQUIRE(texture.is_valid());
	Ref<Image> image = texture->get_image()->duplicate();
	if (image->is_compressed()) {
		image->decompress();
	}
	image->convert(Image::FORMAT_RGBA8);
	return image->get_pixel(p_x, p_y);
}

#define FILM_BYTE(m_value) int(Math::round((m_value) * 255.0f))
#define FILM_FLOAT(m_material, m_name) float(m_material->get(m_name))

TEST_CASE("[SceneTree][Node] GLTF KHR_materials_iridescence factors and textures") {
	init("gltf_iridescence", "res://");
	Node *loaded = gltf_import("res://iridescence_volume.gltf");
	REQUIRE_MESSAGE(loaded != nullptr, "Failed to load glTF.");

	SUBCASE("Factors") {
		Ref<StandardMaterial3D> mat = film_material_of(loaded, "Factors");
		CHECK(bool(mat->get("iridescence_enabled")));
		CHECK(FILM_FLOAT(mat, "iridescence") == doctest::Approx(0.75f));
		CHECK(FILM_FLOAT(mat, "iridescence_ior") == doctest::Approx(1.8f));
		CHECK(FILM_FLOAT(mat, "iridescence_thickness_min") == doctest::Approx(150.0f));
		CHECK(FILM_FLOAT(mat, "iridescence_thickness_max") == doctest::Approx(650.0f));
		CHECK(Ref<Texture2D>(mat->get("iridescence_texture")).is_null());
	}

	SUBCASE("A factor of zero, the default, leaves it off") {
		CHECK_FALSE(bool(film_material_of(loaded, "IridescenceOff")->get("iridescence_enabled")));
	}

	SUBCASE("The specification's defaults") {
		Ref<StandardMaterial3D> mat = film_material_of(loaded, "Shared");
		CHECK(FILM_FLOAT(mat, "iridescence_ior") == doctest::Approx(1.3f));
		CHECK(FILM_FLOAT(mat, "iridescence_thickness_min") == doctest::Approx(100.0f));
		CHECK(FILM_FLOAT(mat, "iridescence_thickness_max") == doctest::Approx(400.0f));
	}

	SUBCASE("One image for both textures is used as it is") {
		const Color c = film_texel(film_material_of(loaded, "Shared"), "iridescence_texture", 1, 2);
		CHECK(FILM_BYTE(c.r) == 200);
		CHECK(FILM_BYTE(c.g) == 110);
	}

	SUBCASE("Separate images are packed, R from the amount and G from the thickness") {
		const Color c = film_texel(film_material_of(loaded, "Separate"), "iridescence_texture", 2, 1);
		CHECK(FILM_BYTE(c.r) == 110);
		CHECK(FILM_BYTE(c.g) == 70);
	}

	SUBCASE("A thickness texture alone leaves the amount alone") {
		const Color c = film_texel(film_material_of(loaded, "ThicknessTextureOnly"), "iridescence_texture", 3, 2);
		CHECK(FILM_BYTE(c.r) == 255);
		CHECK(FILM_BYTE(c.g) == 120);
	}

	SUBCASE("Volume, kept with alpha blended transmission") {
		Ref<StandardMaterial3D> mat = film_material_of(loaded, "Volume");
		CHECK_FALSE(mat->get_feature(BaseMaterial3D::FEATURE_REFRACTION));
		CHECK(FILM_FLOAT(mat, "refraction_thickness") == doctest::Approx(0.25f));
		CHECK(FILM_FLOAT(mat, "refraction_attenuation_distance") == doctest::Approx(0.5f));
		const Color color = Color(mat->get("refraction_attenuation_color")).srgb_to_linear();
		CHECK(color.r == doctest::Approx(0.5f).epsilon(0.001));
		CHECK(color.g == doctest::Approx(0.25f).epsilon(0.001));
		CHECK(color.b == doctest::Approx(0.75f).epsilon(0.001));
		CHECK(FILM_BYTE(film_texel(mat, "refraction_thickness_texture", 0, 2).g) == 120);
	}

	SUBCASE("A volume with no distance absorbs nothing") {
		Ref<StandardMaterial3D> mat = film_material_of(loaded, "VolumeNoDistance");
		CHECK(FILM_FLOAT(mat, "refraction_thickness") == doctest::Approx(0.1f));
		CHECK(Math::is_inf(FILM_FLOAT(mat, "refraction_attenuation_distance")));
	}

	memdelete(loaded);
}

TEST_CASE("[SceneTree][Node] GLTF KHR_materials_volume with refraction") {
	init("gltf_iridescence", "res://");
	HashMap<StringName, Variant> options;
	options["gltf/transmission_mode"] = (int)GLTFDocument::TRANSMISSION_MODE_REFRACTION;
	Node *loaded = gltf_import("res://iridescence_volume.gltf", options);
	REQUIRE_MESSAGE(loaded != nullptr, "Failed to load glTF.");
	Ref<StandardMaterial3D> mat = film_material_of(loaded, "Volume");
	CHECK(mat->get_feature(BaseMaterial3D::FEATURE_REFRACTION));
	CHECK(FILM_FLOAT(mat, "refraction_thickness") == doctest::Approx(0.25f));
	memdelete(loaded);
}

TEST_CASE("[SceneTree][Node] GLTF iridescence and volume survive an export and import") {
	init("gltf_iridescence_roundtrip");

	Ref<Image> film_image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
	film_image->fill(Color::from_rgba8(200, 100, 0, 255));
	Ref<Image> thickness_image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
	thickness_image->fill(Color::from_rgba8(0, 180, 0, 255));

	Node3D *root = memnew(Node3D);
	root->set_name("root");
	SceneTree::get_singleton()->get_root()->add_child(root);
	root->set_owner(SceneTree::get_singleton()->get_root());

	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_name("beetle_mat");
	material->set("iridescence_enabled", true);
	material->set("iridescence", 0.6);
	material->set("iridescence_ior", 1.7);
	material->set("iridescence_thickness_min", 220.0);
	material->set("iridescence_thickness_max", 780.0);
	material->set("iridescence_texture", ImageTexture::create_from_image(film_image));
	material->set_feature(BaseMaterial3D::FEATURE_REFRACTION, true);
	material->set_albedo(Color(1, 1, 1, 0.25));
	material->set("refraction_thickness", 0.3);
	material->set("refraction_attenuation_color", Color(0.8, 0.4, 0.2));
	material->set("refraction_attenuation_distance", 0.7);
	material->set("refraction_thickness_texture", ImageTexture::create_from_image(thickness_image));
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_name("beetle_plane");
	plane->set_material(material);
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_name("beetle");
	instance->set_mesh(plane);
	root->add_child(instance);
	instance->set_owner(SceneTree::get_singleton()->get_root());

	Node *loaded = gltf_export_then_import(root, "gltf_iridescence_roundtrip");
	REQUIRE(loaded != nullptr);
	Ref<StandardMaterial3D> back = film_material_of(loaded, "beetle");
	CHECK(bool(back->get("iridescence_enabled")));
	for (const char *name : { "iridescence", "iridescence_ior", "iridescence_thickness_min", "iridescence_thickness_max", "refraction_thickness", "refraction_attenuation_distance" }) {
		CHECK_MESSAGE(FILM_FLOAT(back, name) == doctest::Approx(FILM_FLOAT(material, name)), name);
	}
	const Color color = back->get("refraction_attenuation_color");
	CHECK(color.r == doctest::Approx(0.8f).epsilon(0.001));
	CHECK(color.g == doctest::Approx(0.4f).epsilon(0.001));
	CHECK(color.b == doctest::Approx(0.2f).epsilon(0.001));
	const Color film = film_texel(back, "iridescence_texture", 0, 0);
	CHECK(FILM_BYTE(film.r) == 200);
	CHECK(FILM_BYTE(film.g) == 100);
	CHECK(FILM_BYTE(film_texel(back, "refraction_thickness_texture", 0, 0).g) == 180);

	memdelete(loaded);
	memdelete(root);
}

#undef FILM_BYTE
#undef FILM_FLOAT

} // namespace TestGltf

#endif // TOOLS_ENABLED
