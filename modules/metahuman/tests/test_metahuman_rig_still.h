/**************************************************************************/
/*  test_metahuman_rig_still.h                                            */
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

#include "test_metahuman_hair.h"
#include "test_metahuman_rig_hidden.h"
#include "test_metahuman_rig_lod.h"

namespace TestMetaHumanRigStill {

// Stands still, so that it never keeps the others running, and says how often it was run.
class StillProbe : public SkeletonModifier3D {
	GDSOFTCLASS(StillProbe, SkeletonModifier3D);

public:
	int runs = 0;
	virtual bool is_modification_unchanged(double p_delta) override { return true; }

protected:
	virtual void _process_modification(double p_delta) override { runs++; }
};

// The skinned face scene, at rest.
struct StillScene : TestMetaHumanRigHidden::SkinnedFaceScene {
	StillScene() {
		probe->set_active(false);
		step();
		step();
	}

	uint64_t runs() const {
		return rig->get_run_count();
	}

	// Frames in which the rig neither ran nor sent anything.
	bool is_still(int p_frames = 30) {
		const uint64_t ran = runs();
		const uint64_t sent = uploads();
		for (int i = 0; i < p_frames; i++) {
			step();
		}
		return runs() == ran && uploads() == sent;
	}
};

// Ran (and, for a change that moves a joint, sent) in the very frame, then still again.
#define CHECK_WAKES(m_scene, m_sends, m_change) \
	do { \
		const uint64_t ran = (m_scene).runs(); \
		const uint64_t sent = (m_scene).uploads(); \
		m_change; \
		(m_scene).step(); \
		CHECK((m_scene).runs() > ran); \
		CHECK((m_scene).uploads() == sent + ((m_sends) ? 1 : 0)); \
		CHECK((m_scene).is_still()); \
	} while (false)

TEST_CASE("[MetaHuman][SceneTree] A still rig costs no run and no upload, and every change wakes it") {
	StillScene scene;
	CHECK(scene.is_still(120));

	CHECK_WAKES(scene, true, scene.set_value("eyeLookLeftL", 0.5));
	CHECK_WAKES(scene, false, scene.set_value("eyeLookLeftL", 0.5));
	CHECK_WAKES(scene, true, scene.rig->reset_controls());
	CHECK_WAKES(scene, false, scene.rig->set_control_mode(MetaHumanRig::CONTROL_MODE_EXPRESSIONS));

	Ref<MetaHumanFacePresets> presets;
	presets.instantiate();
	Dictionary controls;
	controls["CTRL_expressions.eyeLookUpL"] = 0.5;
	Dictionary dictionary;
	dictionary["up"] = controls;
	presets->set_presets(dictionary);
	CHECK_WAKES(scene, false, scene.rig->set_face_presets(presets));
	CHECK_WAKES(scene, true, scene.rig->set_preset("up", 1.0));
	CHECK_WAKES(scene, true, scene.rig->clear_presets());

	// The gaze: its point, its weight, and where the character stands.
	CHECK_WAKES(scene, true, scene.look_left());
	CHECK_WAKES(scene, true, scene.rig->set_look_position(Vector3(-0.6, 1.64, 2.09)));
	CHECK_WAKES(scene, true, scene.rig->set_look_weight(0.5));
	CHECK_WAKES(scene, true, scene.root->set_position(Vector3(0.3, 0, 0)));
	CHECK_WAKES(scene, true, scene.rig->set_look_position_enabled(false));
	// Without a gaze, moving the character is not the rig's business.
	scene.root->set_position(Vector3());
	CHECK(scene.is_still());

	Node3D *target = memnew(Node3D);
	scene.root->add_child(target);
	target->set_position(Vector3(0.6, 1.64, 2));
	scene.rig->set_look_weight(1.0);
	CHECK_WAKES(scene, true, scene.rig->set_look_target(scene.rig->get_path_to(target)));
	CHECK_WAKES(scene, true, target->set_position(Vector3(-0.6, 1.64, 2)));
	CHECK_WAKES(scene, true, memdelete(target));

	// What an animation writes.
	CHECK_WAKES(scene, true, scene.skeleton->set_bone_pose_rotation(1, Quaternion(Vector3(0, 1, 0), 0.3)));
	CHECK_WAKES(scene, false, scene.rig->set_face_lod(0));
	CHECK_WAKES(scene, false, scene.rig->set_body_lod_distances({ 2.0f }));
	CHECK_WAKES(scene, false, scene.rig->set_lod_by_screen_size(false));
	CHECK_WAKES(scene, false, scene.rig->set_blink_duration(0.1));
	// The test DNA's blink moves no joint.
	scene.rig->blink();
	const uint64_t before_blink = scene.runs();
	for (int i = 0; i < 12; i++) {
		scene.step();
	}
	CHECK(scene.runs() >= before_blink + 6);
	CHECK_FALSE(scene.rig->is_blinking());
	CHECK(scene.is_still());
	CHECK_WAKES(scene, true, scene.set_value("eyeLookLeftL", 0.5));
	CHECK_WAKES(scene, true, scene.rig->set_influence(0.5));

	// Turned off, the rig runs no more, and the pose it had written goes.
	const uint64_t sent = scene.uploads();
	scene.rig->set_active(false);
	scene.step();
	CHECK(scene.uploads() == sent + 1);
	CHECK(scene.is_still());
}

TEST_CASE("[MetaHuman][SceneTree] A still rig still blinks on its own, at the time it would have") {
	StillScene scene;
	scene.rig->set_blink_seed(7);
	scene.rig->set_auto_blink_interval_min(1.0);
	scene.rig->set_auto_blink_interval_max(1.0);
	scene.rig->set_auto_blink(true);
	scene.step();
	const uint64_t ran = scene.runs();
	int frames = 1;
	while (!scene.rig->is_blinking() && frames < 120) {
		scene.step();
		frames++;
	}
	CHECK(frames >= 59);
	CHECK(frames <= 62);
	// Not run while it waited.
	CHECK(scene.runs() <= ran + 2);
}

TEST_CASE("[MetaHuman][SceneTree] A still rig changes level of detail when the camera crosses one") {
	TestMetaHumanRigLod::LodScene scene;
	Ref<MetaHumanDNA> dna;
	dna.instantiate();
	dna->set_data(metahuman_make_test_dna(2));
	scene.rig->set_face_dna(dna);
	scene.camera->set_position(Vector3(0, 1.6, 2));
	SceneTree::get_singleton()->process(0.016);
	SceneTree::get_singleton()->process(0.016);
	const uint64_t ran = scene.rig->get_run_count();
	SceneTree::get_singleton()->process(0.016);
	scene.camera->set_position(Vector3(0, 1.6, 2.1));
	SceneTree::get_singleton()->process(0.016);
	CHECK(scene.rig->get_run_count() == ran);
	scene.camera->set_position(Vector3(0, 1.6, 20));
	SceneTree::get_singleton()->process(0.016);
	CHECK(scene.rig->get_run_count() == ran + 1);
	CHECK(scene.rig->get_current_face_lod() == 1);
}

TEST_CASE("[MetaHuman][SceneTree] Resting hair lets the skeleton rest, and wakes it to swing") {
	TestMetaHumanHair::Character character(TestMetaHumanHair::make_simulation());
	StillProbe *probe = memnew(StillProbe);
	character.skeleton->add_child(probe);
	character.run(30);
	int runs = probe->runs;
	character.run(20);
	CHECK(probe->runs == runs);
	character.hair->set_wind(Vector3(5, 0, 0));
	character.run(10);
	CHECK(probe->runs >= runs + 9);
}

} // namespace TestMetaHumanRigStill

#endif // _3D_DISABLED
