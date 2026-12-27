/**************************************************************************/
/*  test_metahuman_rig_lod.h                                              */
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

#include "../metahuman_rig.h"

#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/material.h"

namespace TestMetaHumanRigLod {

struct LodScene {
	SubViewport *viewport = memnew(SubViewport);
	Camera3D *camera = memnew(Camera3D);
	Skeleton3D *skeleton = memnew(Skeleton3D);
	MeshInstance3D *lod0 = memnew(MeshInstance3D);
	MeshInstance3D *lod1 = memnew(MeshInstance3D);
	MetaHumanRig *rig = memnew(MetaHumanRig);

	LodScene() {
		Ref<BoxMesh> box;
		box.instantiate();
		skeleton->add_bone("head");
		lod0->set_name("head_lod0");
		lod0->set_mesh(box);
		lod0->set_visibility_range_end(3.0);
		lod1->set_name("head_lod1");
		lod1->set_mesh(box);
		lod1->set_visibility_range_begin(3.0);
		lod1->set_visibility_range_end(8.0);
		rig->set_face_lod_distances({ 3.0f, 8.0f });
		skeleton->add_child(lod0);
		skeleton->add_child(lod1);
		skeleton->add_child(rig);
		viewport->set_size(Size2i(1920, 1080));
		viewport->add_child(camera);
		viewport->add_child(skeleton);
		SceneTree::get_singleton()->get_root()->add_child(viewport);
		camera->make_current();
	}

	void look_from(float p_distance) {
		camera->set_position(Vector3(0, 0, p_distance));
		SceneTree::get_singleton()->process(0.016);
		SceneTree::get_singleton()->process(0.016);
	}

	bool draws(const MeshInstance3D *p_mesh, float p_distance) const {
		return (p_mesh->get_visibility_range_begin() == 0 || p_distance >= p_mesh->get_visibility_range_begin()) &&
				(p_mesh->get_visibility_range_end() == 0 || p_distance <= p_mesh->get_visibility_range_end());
	}

	~LodScene() {
		memdelete(viewport);
	}
};

TEST_CASE("[MetaHuman][SceneTree] LODs switch on the size on screen, with hysteresis") {
	LodScene scene;

	// The lens and height the distances are meant for.
	scene.look_from(1.0);
	CHECK(scene.draws(scene.lod0, 1.0));
	CHECK_FALSE(scene.draws(scene.lod1, 1.0));

	// A narrow lens shows the head as large at 10 m as the usual one does at 2.3 m.
	scene.camera->set_fov(20);
	scene.look_from(10.0);
	CHECK(scene.draws(scene.lod0, 10.0));
	CHECK_FALSE(scene.draws(scene.lod1, 10.0));

	// Twice the lines, twice the distance.
	scene.camera->set_fov(75);
	scene.viewport->set_size(Size2i(3840, 2160));
	scene.look_from(5.0);
	CHECK(scene.draws(scene.lod0, 5.0));

	// Swaying 10 cm round a threshold switches once at most, and exactly one LOD draws.
	scene.viewport->set_size(Size2i(1920, 1080));
	scene.look_from(2.5);
	int switches = 0;
	bool near_lod = true;
	for (int i = 0; i < 8; i++) {
		const float distance = i % 2 ? 2.9 : 3.1;
		scene.look_from(distance);
		const bool now = scene.draws(scene.lod0, distance);
		CHECK(now != scene.draws(scene.lod1, distance));
		switches += now != near_lod;
		near_lod = now;
	}
	CHECK(switches <= 1);

	// Switched off, the authored ranges come back (the rig is past nothing at 1 m).
	scene.rig->set_lod_by_screen_size(false);
	scene.camera->set_fov(20);
	scene.look_from(1.0);
	CHECK(scene.lod0->get_visibility_range_end() == doctest::Approx(3.3));
}

TEST_CASE("[MetaHuman][SceneTree] Thinning strand sets are told the screen factor and where the head has gone") {
	LodScene scene;
	Ref<BoxMesh> box;
	box.instantiate();
	Ref<ShaderMaterial> material;
	material.instantiate();
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code("shader_type spatial; uniform vec3 thin_center; instance uniform vec4 thin_view = vec4(0.0, 0.0, 0.0, 1.0);");
	material->set_shader(shader);
	const Vector3 center(0, 1.6, 0);
	material->set_shader_parameter("thin_center", center);
	box->set_material(material);
	MeshInstance3D *strands = memnew(MeshInstance3D);
	strands->set_mesh(box);
	strands->set_visibility_range_end(3.0);
	scene.skeleton->add_child(strands);

	// Half the focal length's worth of the reference lens: everything measured at half.
	scene.camera->set_fov(75);
	scene.viewport->set_size(Size2i(3840, 2160));
	scene.look_from(4.0);
	Vector4 view = strands->get_instance_shader_parameter("thin_view");
	CHECK(view.w == doctest::Approx(0.5));
	CHECK(Vector3(view.x, view.y, view.z).length() < 0.001);

	// The head walks 2 m off through its bone, with the node where it was.
	scene.skeleton->set_bone_pose_position(0, Vector3(2, 0, 0));
	scene.look_from(4.0);
	view = strands->get_instance_shader_parameter("thin_view");
	CHECK(Vector3(view.x, view.y, view.z).is_equal_approx(Vector3(2, 0, 0)));
}

} // namespace TestMetaHumanRigLod

#endif // _3D_DISABLED
