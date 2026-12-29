/**************************************************************************/
/*  test_metahuman_rig_face.h                                             */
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
#include "tests/test_utils.h"

#ifndef _3D_DISABLED

#include "../metahuman_rig.h"
#include "metahuman_test_dna.h"

#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/animation/animation_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace TestMetaHumanRigFace {

// The poses as the rig left them: the skeleton restores them after its update.
class PoseProbe : public SkeletonModifier3D {
public:
	Transform3D poses[4];

	virtual void _process_modification(double p_delta) override {
		for (int i = 0; i < get_skeleton()->get_bone_count(); i++) {
			poses[i] = get_skeleton()->get_bone_global_pose(i);
		}
	}
};

// A head 1.6 m up, facing +Z, with its eyes 6 cm apart.
struct FaceScene {
	Node3D *root = memnew(Node3D);
	Skeleton3D *skeleton = memnew(Skeleton3D);
	MetaHumanRig *rig = memnew(MetaHumanRig);
	PoseProbe *probe = memnew(PoseProbe);
	Ref<MetaHumanDNA> dna;

	FaceScene() {
		const char *bones[] = { "root", "head", "FACIAL_L_Eye", "FACIAL_R_Eye" };
		const int parents[] = { -1, 0, 1, 1 };
		const Vector3 rests[] = { Vector3(), Vector3(0, 1.6, 0), Vector3(0.03, 0.04, 0.09), Vector3(-0.03, 0.04, 0.09) };
		for (int i = 0; i < 4; i++) {
			skeleton->add_bone(bones[i]);
			skeleton->set_bone_parent(i, parents[i]);
			skeleton->set_bone_rest(i, Transform3D(Basis(), rests[i]));
		}
		skeleton->reset_bone_poses();
		dna.instantiate();
		dna->set_data(metahuman_make_test_dna());
		rig->set_face_dna(dna);
		skeleton->add_child(rig);
		skeleton->add_child(probe);
		root->add_child(skeleton);
		SceneTree::get_singleton()->get_root()->add_child(root);
		step();
	}

	void step(double p_delta = 1.0 / 60.0) {
		SceneTree::get_singleton()->process(p_delta);
	}

	float final_value(const char *p_control) const {
		return rig->get_final_control(String("CTRL_expressions.") + p_control);
	}

	void set_value(const char *p_control, float p_value) {
		rig->set_control(String("CTRL_expressions.") + p_control, p_value);
	}

	// How far, in degrees, an eye (2 or 3) looks away from a point.
	real_t miss(int p_eye, const Vector3 &p_point) const {
		const Vector3 forward = probe->poses[p_eye].basis.xform(Vector3(0, 0, 1)).normalized();
		return Math::rad_to_deg(forward.angle_to(p_point - probe->poses[p_eye].origin));
	}

	~FaceScene() {
		memdelete(root);
	}
};

TEST_CASE("[MetaHuman][SceneTree] A DNA is read while its resource loads, not when the first rig needs it") {
	Ref<MetaHumanDNA> dna;
	dna.instantiate();
	dna->set_data(metahuman_make_test_dna());
	CHECK(dna->is_loaded());

	const String path = TestUtils::get_temp_path("metahuman_dna_load.res");
	REQUIRE(ResourceSaver::save(dna, path) == OK);
	const Ref<MetaHumanDNA> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->is_loaded());
}

TEST_CASE("[MetaHuman][SceneTree] The eyes turn to a gaze target, each from its own center") {
	FaceScene scene;
	CHECK(scene.dna->is_valid());
	const Vector3 eyes(0, 1.64, 0.09);

	// Toward the character's left (+X), and up.
	scene.rig->set_look_position(eyes + Vector3(0.6, 0.3, 2.0));
	scene.rig->set_look_position_enabled(true);
	scene.step();
	for (int eye : { 2, 3 }) {
		CHECK(scene.miss(eye, scene.rig->get_look_position()) < 1.0);
	}
	CHECK(scene.final_value("eyeLookLeftL") == doctest::Approx(Math::rad_to_deg(Math::atan2(0.57, 2.0)) / 42.0).epsilon(0.02));
	CHECK(scene.final_value("eyeLookLeftR") == doctest::Approx(Math::rad_to_deg(Math::atan2(0.63, 2.0)) / 37.0).epsilon(0.02));
	CHECK(scene.final_value("eyeLookRightL") == 0.0f);
	CHECK(scene.final_value("eyeLookUpL") > 0.1f);
	CHECK(scene.final_value("eyeLookDownL") == 0.0f);
	CHECK_MESSAGE(scene.rig->get_control("CTRL_expressions.eyeLookLeftL") == 0.0f, "the control itself is left alone");

	// Down and to the right.
	scene.rig->set_look_position(eyes + Vector3(-0.5, -0.5, 1.5));
	scene.step();
	for (int eye : { 2, 3 }) {
		CHECK(scene.miss(eye, scene.rig->get_look_position()) < 2.0);
	}
	CHECK(scene.final_value("eyeLookRightL") > 0.3f);
	CHECK(scene.final_value("eyeLookDownR") > 0.3f);
	CHECK(scene.final_value("eyeLookLeftL") == 0.0f);

	// Something 15 cm from the face: both turn in.
	scene.rig->set_look_position(eyes + Vector3(0, 0, 0.15));
	scene.step();
	CHECK(scene.final_value("eyeLookRightL") > 0.25f);
	CHECK(scene.final_value("eyeLookLeftR") > 0.25f);
	CHECK(scene.final_value("eyeLookLeftL") == 0.0f);
	CHECK(scene.final_value("eyeLookRightR") == 0.0f);
	for (int eye : { 2, 3 }) {
		CHECK(scene.miss(eye, scene.rig->get_look_position()) < 1.0);
	}

	// The head turns, the eyes hold the point.
	scene.skeleton->set_bone_pose_rotation(1, Quaternion(Vector3(0, 1, 0), Math::deg_to_rad(25.0)));
	const Vector3 ahead(0, 1.64, 2.0);
	scene.rig->set_look_position(ahead);
	scene.step();
	CHECK(scene.final_value("eyeLookRightL") > 0.5f);
	for (int eye : { 2, 3 }) {
		CHECK(scene.miss(eye, ahead) < 2.0);
	}
	scene.skeleton->reset_bone_poses();

	// Past the eyes' range they stop just short of its end.
	scene.rig->set_look_position(eyes + Vector3(2.0, 0, 0.6));
	scene.step();
	CHECK(scene.final_value("eyeLookLeftL") > 0.95f);
	CHECK(scene.final_value("eyeLookLeftL") <= 1.0f);

	// Behind the head they let go.
	scene.rig->set_look_position(eyes + Vector3(0.1, 0, -2.0));
	scene.step();
	CHECK(scene.final_value("eyeLookLeftL") == 0.0f);

	// Half the weight, half the way from the control to the target.
	scene.set_value("eyeLookUpL", 0.6);
	scene.rig->set_look_position(eyes + Vector3(0, 0, 100.0));
	scene.rig->set_look_weight(0.5);
	scene.step();
	CHECK(scene.final_value("eyeLookUpL") == doctest::Approx(0.3).epsilon(0.02));
	scene.rig->set_look_weight(0.0);
	scene.step();
	CHECK(scene.final_value("eyeLookUpL") == 0.6f);

	// A node as the target, over the position.
	Node3D *target = memnew(Node3D);
	target->set_name("Target");
	scene.root->add_child(target);
	target->set_position(eyes + Vector3(0.7, 0, 2.0));
	scene.rig->set_look_weight(1.0);
	scene.rig->set_look_target(scene.rig->get_path_to(target));
	scene.step();
	CHECK(scene.final_value("eyeLookLeftL") > 0.3f);
	target->set_position(eyes + Vector3(-0.7, 0, 2.0));
	scene.step();
	CHECK(scene.final_value("eyeLookLeftL") == 0.0f);
	CHECK(scene.final_value("eyeLookRightL") > 0.3f);
}

TEST_CASE("[MetaHuman][SceneTree] A blink shuts the lids and leaves them where they were") {
	FaceScene scene;
	// An expression holds the lids partly shut and another control wide.
	scene.set_value("eyeBlinkL", 0.3);
	scene.set_value("eyeWidenR", 0.8);

	// At 60 and at 10 frames a second, at least one frame is fully shut.
	for (double delta : { 1.0 / 60.0, 1.0 / 10.0 }) {
		scene.rig->blink();
		CHECK(scene.rig->is_blinking());
		int shut = 0;
		float previous = 0.3;
		bool turned = false;
		for (int i = 0; i < 20; i++) {
			scene.step(delta);
			const float left = scene.final_value("eyeBlinkL");
			const float right = scene.final_value("eyeBlinkR");
			CHECK(left >= 0.3f);
			if (left > 0.999f && right > 0.999f) {
				shut++;
				CHECK(scene.final_value("eyeWidenR") == 0.0f);
			}
			// One close and one open.
			CHECK_FALSE((turned && left > previous + 0.001f));
			turned = turned || left < previous - 0.001f;
			previous = left;
		}
		CHECK(shut >= 1);
		CHECK_FALSE(scene.rig->is_blinking());
		CHECK(scene.final_value("eyeBlinkL") == 0.3f);
		CHECK(scene.final_value("eyeBlinkR") == 0.0f);
		CHECK(scene.final_value("eyeWidenR") == 0.8f);
		CHECK(scene.rig->get_control("CTRL_expressions.eyeBlinkL") == 0.3f);
	}

	// Closing is faster than opening.
	int closing = 0;
	int opening = 0;
	for (int i = 1; i < 150; i++) {
		const float change = MetaHumanRig::blink_curve(i * 0.001, 0.15) - MetaHumanRig::blink_curve((i - 1) * 0.001, 0.15);
		closing += change > 0;
		opening += change < 0;
	}
	CHECK(closing < opening);
}

TEST_CASE("[MetaHuman][SceneTree] Auto blinks come at seeded random intervals") {
	FaceScene a;
	FaceScene b;
	for (FaceScene *scene : { &a, &b }) {
		scene->rig->set_blink_seed(7);
		scene->rig->set_auto_blink_interval_min(1.0);
		scene->rig->set_auto_blink_interval_max(3.0);
		scene->rig->set_auto_blink(true);
	}
	Vector<int> starts;
	bool was_blinking = false;
	// Both rigs are in the one tree, so a frame steps both.
	for (int frame = 0; frame < 60 * 30; frame++) {
		a.step();
		CHECK(a.rig->get_blink_amount() == b.rig->get_blink_amount());
		if (a.rig->is_blinking() && !was_blinking) {
			starts.push_back(frame);
		}
		was_blinking = a.rig->is_blinking();
	}
	REQUIRE(starts.size() >= 8);
	bool all_equal = true;
	for (int i = 1; i < starts.size(); i++) {
		const float interval = (starts[i] - starts[i - 1]) / 60.0 - 0.15;
		CHECK(interval > 0.95f);
		CHECK(interval < 3.1f);
		all_equal = all_equal && Math::abs(starts[i] - starts[i - 1] - (starts[1] - starts[0])) < 3;
	}
	CHECK_FALSE(all_equal);

	a.rig->set_auto_blink(false);
	for (int frame = 0; frame < 60 * 10; frame++) {
		a.step();
		CHECK_FALSE((frame > 10 && a.rig->is_blinking()));
	}
}

TEST_CASE("[MetaHuman][SceneTree] Face presets add to the controls by weight") {
	FaceScene scene;
	CHECK(scene.rig->get_preset_names().has("smile"));
	CHECK(scene.rig->get_preset_names().size() == 19);
	const float smile = Dictionary(Dictionary(MetaHumanFacePresets::create_default()->get_presets()["smile"]))["CTRL_expressions.mouthCornerPullL"];
	CHECK(smile > 0.0f);

	scene.set_value("mouthCornerPullR", 0.2);
	scene.rig->set_preset("smile", 0.5);
	scene.step();
	CHECK(scene.final_value("mouthCornerPullL") == doctest::Approx(0.5 * smile));
	CHECK(scene.final_value("mouthCornerPullR") == doctest::Approx(0.2 + 0.5 * smile));
	CHECK(float(scene.rig->get("preset_weights/smile")) == 0.5f);
	ERR_PRINT_OFF;
	scene.rig->set_preset("no_such_face", 1.0);
	ERR_PRINT_ON;
	CHECK(scene.rig->get_preset("no_such_face") == 0.0f);

	// A game's own set, over one control twice: the sum stops at 1.
	Ref<MetaHumanFacePresets> own;
	own.instantiate();
	Dictionary gape;
	gape["CTRL_expressions.jawOpen"] = 0.7;
	gape["CTRL_expressions.not_on_this_rig"] = 1.0;
	Dictionary presets;
	presets["a"] = gape;
	presets["b"] = gape;
	own->set_presets(presets);
	scene.rig->clear_presets();
	scene.rig->set_face_presets(own);
	scene.rig->set_preset("a", 1.0);
	scene.rig->set_preset("b", 1.0);
	scene.step();
	CHECK(scene.final_value("jawOpen") == 1.0f);
	CHECK(scene.final_value("mouthCornerPullL") == 0.0f);
	scene.rig->set_preset("b", 0.0);
	scene.step();
	CHECK(scene.final_value("jawOpen") == doctest::Approx(0.7));

	scene.rig->clear_presets();
	scene.step();
	CHECK(scene.final_value("jawOpen") == 0.0f);
	CHECK(scene.final_value("mouthCornerPullR") == 0.2f);
}

TEST_CASE("[MetaHuman][SceneTree] The layers go on top of what an AnimationPlayer writes") {
	FaceScene scene;
	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length(10.0);
	const char *keys[] = { "expressions/CTRL_expressions.jawOpen", "expressions/CTRL_expressions.eyeLookUpL", "expressions/CTRL_expressions.eyeBlinkL" };
	const float values[] = { 0.25, 0.5, 0.4 };
	for (int i = 0; i < 3; i++) {
		const int track = animation->add_track(Animation::TYPE_VALUE);
		animation->track_set_path(track, NodePath(String("Skeleton/Rig:") + keys[i]));
		animation->track_insert_key(track, 0.0, values[i]);
		animation->track_insert_key(track, 10.0, values[i]);
	}
	scene.skeleton->set_name("Skeleton");
	scene.rig->set_name("Rig");
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("face", animation);
	AnimationPlayer *player = memnew(AnimationPlayer);
	scene.root->add_child(player);
	player->add_animation_library("", library);
	player->play("face");

	Ref<MetaHumanFacePresets> own;
	own.instantiate();
	Dictionary open;
	open["CTRL_expressions.jawOpen"] = 0.5;
	Dictionary presets;
	presets["open"] = open;
	own->set_presets(presets);
	scene.rig->set_face_presets(own);
	scene.rig->set_preset("open", 1.0);
	scene.rig->set_look_position(Vector3(0, 1.64, 100.0));
	scene.rig->set_look_position_enabled(true);
	scene.rig->blink();
	bool shut = false;
	for (int i = 0; i < 30; i++) {
		scene.step();
		shut = shut || scene.final_value("eyeBlinkL") > 0.999f;
	}
	CHECK(shut);
	CHECK(scene.rig->get_control("CTRL_expressions.jawOpen") == 0.25f);
	CHECK_MESSAGE(scene.final_value("jawOpen") == doctest::Approx(0.75), "the preset adds to the animation");
	CHECK_MESSAGE(scene.final_value("eyeLookUpL") < 0.01f, "the gaze target replaces the animation's eye look");
	CHECK_MESSAGE(scene.final_value("eyeBlinkL") == doctest::Approx(0.4), "the animation's lids come back after a blink");
}

TEST_CASE("[MetaHuman][SceneTree] With no gaze, blink or preset the face gets exactly its controls") {
	FaceScene scene;
	const PackedStringArray names = scene.rig->get_control_names();
	for (int i = 0; i < names.size(); i++) {
		scene.rig->set_control(names[i], (i % 4) * 0.25f);
	}
	for (int frame = 0; frame < 600; frame++) {
		scene.step();
	}
	for (const String &name : names) {
		CHECK(scene.rig->get_final_control(name) == scene.rig->get_control(name));
	}
	CHECK_FALSE(scene.rig->is_blinking());
	CHECK(scene.rig->get_look_target().is_empty());
	CHECK_FALSE(scene.rig->is_look_position_enabled());
}

} // namespace TestMetaHumanRigFace

#endif // _3D_DISABLED
