/**************************************************************************/
/*  test_scene_importer_version.cpp                                       */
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

TEST_FORCE_LINK(test_scene_importer_version)

#ifdef TOOLS_ENABLED
#ifndef _3D_DISABLED

#include "editor/import/3d/resource_importer_scene.h"
#include "scene/3d/node_3d.h"
#include "tests/test_utils.h"

namespace TestSceneImporterVersion {

class VersionedSceneImporter : public EditorSceneFormatImporter {
	GDCLASS(VersionedSceneImporter, EditorSceneFormatImporter);

public:
	int version = 0;
	String extension;

	virtual void get_extensions(List<String> *r_extensions) const override { r_extensions->push_back(extension); }
	virtual int get_import_version() const override { return version; }
	virtual Node *import_scene(const String &p_path, uint32_t p_flags, const HashMap<StringName, Variant> &p_options, List<String> *r_missing_deps, Error *r_err = nullptr) override {
		return memnew(Node3D);
	}
};

TEST_CASE("[SceneTree][SceneImporterVersion] A newer scene importer asks for its own files again, and for no others") {
	Ref<VersionedSceneImporter> versioned;
	versioned.instantiate();
	versioned->extension = "versioned";
	Ref<VersionedSceneImporter> plain;
	plain.instantiate();
	plain->extension = "plain";
	ResourceImporterScene::add_scene_importer(versioned);
	ResourceImporterScene::add_scene_importer(plain);

	Ref<ResourceImporterScene> importer = memnew(ResourceImporterScene("PackedScene"));
	const String unversioned_settings = importer->get_import_settings_string();
	CHECK(importer->are_import_settings_valid("res://a.versioned", Dictionary()));

	versioned->version = 1;
	// The changed string is what makes the file system look at files its cache calls unchanged.
	const String first_settings = importer->get_import_settings_string();
	CHECK(first_settings != unversioned_settings);
	// Imported before there was a version.
	CHECK_FALSE(importer->are_import_settings_valid("res://a.versioned", Dictionary()));
	CHECK_FALSE(importer->are_import_settings_valid("res://a.VERSIONED", Dictionary()));
	CHECK(importer->are_import_settings_valid("res://a.plain", Dictionary()));
	CHECK(importer->are_import_settings_valid("res://a.unknown", Dictionary()));

	// An import records the version it was made with.
	HashMap<StringName, Variant> options;
	List<ResourceImporter::ImportOption> defaults;
	importer->get_import_options("res://a.versioned", &defaults);
	for (const ResourceImporter::ImportOption &option : defaults) {
		options[option.option.name] = option.default_value;
	}
	Variant metadata;
	const String save_path = TestUtils::get_temp_path("versioned_scene");
	REQUIRE(importer->import(ResourceUID::INVALID_ID, "res://a.versioned", save_path, options, nullptr, nullptr, &metadata) == OK);
	CHECK(importer->are_import_settings_valid("res://a.versioned", metadata));
	Variant plain_metadata;
	REQUIRE(importer->import(ResourceUID::INVALID_ID, "res://a.plain", save_path, options, nullptr, nullptr, &plain_metadata) == OK);
	CHECK_MESSAGE(plain_metadata.get_type() == Variant::NIL, "An importer without a version must leave .import files as they were.");

	versioned->version = 2;
	CHECK(importer->get_import_settings_string() != first_settings);
	CHECK_FALSE(importer->are_import_settings_valid("res://a.versioned", metadata));
	// An older editor does not import what a newer one made.
	versioned->version = 1;
	Dictionary newer;
	newer["scene_importer_version"] = 2;
	CHECK(importer->are_import_settings_valid("res://a.versioned", newer));

	ResourceImporterScene::remove_scene_importer(plain);
	ResourceImporterScene::remove_scene_importer(versioned);
}

} // namespace TestSceneImporterVersion

#endif // _3D_DISABLED
#endif // TOOLS_ENABLED
