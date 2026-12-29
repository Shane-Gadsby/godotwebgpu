/**************************************************************************/
/*  test_metahuman_rig_hidden.h                                           */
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

#include "tests/test_macros.h"

#ifndef _3D_DISABLED

#include "test_metahuman_rig_face.h"

#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/resources/3d/primitive_meshes.h"

namespace TestMetaHumanRigHidden {

// The face scene with a skinned mesh, looking to the character's left once stepped.
struct SkinnedFaceScene : TestMetaHumanRigFace::FaceScene {
	MeshInstance3D *mesh = memnew(MeshInstance3D);

	SkinnedFaceScene() {
		Ref<BoxMesh> box;
		box.instantiate();
		mesh->set_mesh(box);
		mesh->set_skeleton_path(NodePath(".."));
		skeleton->add_child(mesh);
		step();
	}

	void look_left() {
		rig->set_look_position(Vector3(0.6, 1.64, 2.09));
		rig->set_look_position_enabled(true);
	}

	uint64_t uploads() const {
		return mesh->get_skin_reference()->get_upload_count();
	}
};

TEST_CASE("[MetaHuman][SceneTree] A rig with every mesh hidden does not evaluate") {
	SkinnedFaceScene scene;
	scene.mesh->set_visible(false);
	const uint64_t sent = scene.uploads();
	scene.look_left();
	scene.step();
	scene.step();
	CHECK(scene.final_value("eyeLookLeftL") == 0.0f);
	CHECK(scene.uploads() == sent);
}

TEST_CASE("[MetaHuman][SceneTree] A character shown again is posed before its first frame") {
	SkinnedFaceScene scene;
	scene.root->set_visible(false);
	const uint64_t sent = scene.uploads();
	scene.look_left();
	scene.step();
	CHECK(scene.final_value("eyeLookLeftL") == 0.0f);

	// What a frame does between a script showing it and drawing it.
	scene.root->set_visible(true);
	MessageQueue::get_singleton()->flush();
	CHECK(scene.final_value("eyeLookLeftL") > 0.3f);
	CHECK(scene.miss(2, scene.rig->get_look_position()) < 1.0);
	CHECK(scene.uploads() == sent + 1);
}

TEST_CASE("[MetaHuman][SceneTree] A character off screen still moves, for its shadow") {
	SkinnedFaceScene scene;
	Camera3D *camera = memnew(Camera3D);
	scene.root->add_child(camera);
	// Beyond the character, facing away from it.
	camera->set_position(Vector3(0, 1.6, -5));
	camera->make_current();
	scene.mesh->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_SHADOWS_ONLY);
	const uint64_t sent = scene.uploads();
	scene.look_left();
	scene.step();
	CHECK(scene.final_value("eyeLookLeftL") > 0.3f);
	CHECK(scene.uploads() > sent);
}

} // namespace TestMetaHumanRigHidden

#endif // _3D_DISABLED
