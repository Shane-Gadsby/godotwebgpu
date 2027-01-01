/**************************************************************************/
/*  test_skeleton_3d.cpp                                                  */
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

TEST_FORCE_LINK(test_skeleton_3d)

#include "tests/signal_watcher.h"

#ifndef _3D_DISABLED

#include "scene/3d/bone_attachment_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/3d/skeleton_modifier_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/primitive_meshes.h"

namespace TestSkeleton3D {

TEST_CASE("[Skeleton3D] Test per-bone meta") {
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->add_bone("root");
	skeleton->set_bone_rest(0, Transform3D());

	// Adding meta to bone.
	skeleton->set_bone_meta(0, "key1", "value1");
	skeleton->set_bone_meta(0, "key2", 12345);
	CHECK_MESSAGE(skeleton->get_bone_meta(0, "key1") == "value1", "Bone meta missing.");
	CHECK_MESSAGE(skeleton->get_bone_meta(0, "key2") == Variant(12345), "Bone meta missing.");

	// Rename bone and check if meta persists.
	skeleton->set_bone_name(0, "renamed_root");
	CHECK_MESSAGE(skeleton->get_bone_meta(0, "key1") == "value1", "Bone meta missing.");
	CHECK_MESSAGE(skeleton->get_bone_meta(0, "key2") == Variant(12345), "Bone meta missing.");

	// Retrieve list of keys.
	List<StringName> keys;
	skeleton->get_bone_meta_list(0, &keys);
	CHECK_MESSAGE(keys.size() == 2, "Wrong number of bone meta keys.");
	CHECK_MESSAGE(keys.find("key1"), "key1 not found in bone meta list");
	CHECK_MESSAGE(keys.find("key2"), "key2 not found in bone meta list");

	// Removing meta.
	skeleton->set_bone_meta(0, "key1", Variant());
	skeleton->set_bone_meta(0, "key2", Variant());
	CHECK_MESSAGE(!skeleton->has_bone_meta(0, "key1"), "Bone meta key1 should be deleted.");
	CHECK_MESSAGE(!skeleton->has_bone_meta(0, "key2"), "Bone meta key2 should be deleted.");
	List<StringName> should_be_empty_keys;
	skeleton->get_bone_meta_list(0, &should_be_empty_keys);
	CHECK_MESSAGE(should_be_empty_keys.size() == 0, "Wrong number of bone meta keys.");

	// Deleting non-existing key should succeed.
	skeleton->set_bone_meta(0, "non-existing-key", Variant());
	memdelete(skeleton);
}

TEST_CASE("[Skeleton3D][SceneTree] The pose is not sent to the server while every skinned mesh is hidden") {
	Node3D *root = memnew(Node3D);
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->add_bone("root");
	root->add_child(skeleton);
	Ref<BoxMesh> box;
	box.instantiate();
	MeshInstance3D *mesh = memnew(MeshInstance3D);
	mesh->set_mesh(box);
	mesh->set_skeleton_path(NodePath(".."));
	mesh->set_visible(false);
	skeleton->add_child(mesh);
	BoneAttachment3D *attachment = memnew(BoneAttachment3D);
	attachment->set_bone_name("root");
	skeleton->add_child(attachment);
	SceneTree::get_singleton()->get_root()->add_child(root);
	SceneTree::get_singleton()->process(0.016);

	const Ref<SkinReference> skin = mesh->get_skin_reference();
	REQUIRE(skin.is_valid());
	// The first pose goes even to a hidden mesh, so that the server never holds an empty skeleton.
	CHECK(skin->get_upload_count() == 1);
	CHECK(skeleton->is_skin_in_use() == false);

	Array no_arguments;
	no_arguments.push_back(Array()); // Not `{ Array() }`: MSVC takes that as a copy of the empty array.
	SIGNAL_WATCH(skeleton, "skeleton_updated");
	skeleton->set_bone_pose_position(0, Vector3(1, 0, 0));
	SceneTree::get_singleton()->process(0.016);
	CHECK(skin->get_upload_count() == 1);
	// Everything else behaves as before.
	SIGNAL_CHECK("skeleton_updated", no_arguments);
	SIGNAL_UNWATCH(skeleton, "skeleton_updated");
	CHECK(skeleton->get_bone_global_pose(0).origin == Vector3(1, 0, 0));
	CHECK(attachment->get_position() == Vector3(1, 0, 0));

	// Shown: sent once, before the frame is drawn (the message queue is flushed, no process step).
	mesh->set_visible(true);
	MessageQueue::get_singleton()->flush();
	CHECK(skin->get_upload_count() == 2);
	MessageQueue::get_singleton()->flush();
	CHECK(skin->get_upload_count() == 2);

	// A hidden ancestor hides too, and showing it sends the pose.
	root->set_visible(false);
	skeleton->set_bone_pose_position(0, Vector3(2, 0, 0));
	SceneTree::get_singleton()->process(0.016);
	CHECK(skin->get_upload_count() == 2);
	root->set_visible(true);
	MessageQueue::get_singleton()->flush();
	CHECK(skin->get_upload_count() == 3);

	// A second mesh on the same skin that is seen keeps it up to date.
	mesh->set_visible(false);
	MeshInstance3D *other = memnew(MeshInstance3D);
	other->set_mesh(box);
	other->set_skin(skin->get_skin());
	other->set_skeleton_path(NodePath(".."));
	skeleton->add_child(other);
	SceneTree::get_singleton()->process(0.016);
	CHECK(other->get_skin_reference() == skin);
	const uint64_t before = skin->get_upload_count();
	skeleton->set_bone_pose_position(0, Vector3(3, 0, 0));
	SceneTree::get_singleton()->process(0.016);
	CHECK(skin->get_upload_count() == before + 1);

	// And the last one seen going away stops it again.
	memdelete(other);
	skeleton->set_bone_pose_position(0, Vector3(4, 0, 0));
	SceneTree::get_singleton()->process(0.016);
	CHECK(skin->get_upload_count() == before + 1);

	// A mesh that joins a skipped skin and is seen gets the pose at once.
	MeshInstance3D *late = memnew(MeshInstance3D);
	late->set_mesh(box);
	late->set_skin(skin->get_skin());
	late->set_skeleton_path(NodePath(".."));
	skeleton->add_child(late);
	MessageQueue::get_singleton()->flush();
	CHECK(skin->get_upload_count() == before + 2);
	memdelete(late);

	// Whoever takes the skeleton's RID gets the current pose, and every one after it.
	skeleton->set_bone_pose_position(0, Vector3(5, 0, 0));
	SceneTree::get_singleton()->process(0.016);
	CHECK(skin->get_upload_count() == before + 2);
	skin->get_skeleton();
	CHECK(skin->get_upload_count() == before + 3);
	skeleton->set_bone_pose_position(0, Vector3(6, 0, 0));
	SceneTree::get_singleton()->process(0.016);
	CHECK(skin->get_upload_count() == before + 4);

	// A skin with no mesh to ask is always sent.
	const Ref<SkinReference> by_hand = skeleton->register_skin(skeleton->create_skin_from_rest_transforms());
	SceneTree::get_singleton()->process(0.016);
	const uint64_t sent = by_hand->get_upload_count();
	skeleton->set_bone_pose_position(0, Vector3(7, 0, 0));
	SceneTree::get_singleton()->process(0.016);
	CHECK(by_hand->get_upload_count() == sent + 1);

	memdelete(root);
}

// Writes one pose over and over, and says so only when asked to.
class SamePoseModifier : public SkeletonModifier3D {
	GDSOFTCLASS(SamePoseModifier, SkeletonModifier3D);

public:
	Vector3 position = Vector3(1, 0, 0);
	bool unchanged = false;
	int runs = 0;
	int skips = 0;
	virtual bool is_modification_unchanged(double p_delta) override { return unchanged; }
	virtual void skip_modification(double p_delta) override { skips++; }

protected:
	virtual void _process_modification(double p_delta) override {
		runs++;
		get_skeleton()->set_bone_pose_position(0, position);
	}
};

TEST_CASE("[SceneTree][Skeleton3D] Bones that have not changed are not sent again") {
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->add_bone("root");
	SamePoseModifier *modifier = memnew(SamePoseModifier);
	skeleton->add_child(modifier);
	const Ref<SkinReference> skin = skeleton->register_skin(skeleton->create_skin_from_rest_transforms());
	SceneTree::get_singleton()->get_root()->add_child(skeleton);
	SceneTree::get_singleton()->process(0.016);
	const uint64_t sent = skin->get_upload_count();
	const int runs = modifier->runs;

	SceneTree::get_singleton()->process(0.016);
	SceneTree::get_singleton()->process(0.016);
	CHECK(modifier->runs == runs + 2);
	CHECK(skin->get_upload_count() == sent);

	modifier->position = Vector3(2, 0, 0);
	SceneTree::get_singleton()->process(0.016);
	CHECK(skin->get_upload_count() == sent + 1);

	// A changed skin is sent whatever its bones are.
	skin->get_skin()->emit_changed();
	SceneTree::get_singleton()->process(0.016);
	CHECK(skin->get_upload_count() == sent + 2);

	// Told that nothing would change, the skeleton does not run it at all.
	modifier->unchanged = true;
	const int before = modifier->runs;
	SceneTree::get_singleton()->process(0.016);
	CHECK(modifier->runs == before);
	CHECK(modifier->skips == 1);
	// A pose written from outside still runs it.
	skeleton->set_bone_pose_position(0, Vector3(3, 0, 0));
	SceneTree::get_singleton()->process(0.016);
	CHECK(modifier->runs > before);

	memdelete(skeleton);
}

} // namespace TestSkeleton3D

#endif // _3D_DISABLED
