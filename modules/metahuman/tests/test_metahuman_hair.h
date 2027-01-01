/**************************************************************************/
/*  test_metahuman_hair.h                                                 */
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

#include "../metahuman_hair_simulator.h"

#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "tests/test_macros.h"

namespace TestMetaHumanHair {

constexpr int GUIDES = 4;
constexpr int POINTS = 8;

// A head bone 1.6 m up with four guides sticking out of it sideways, so that gravity bends them.
inline Ref<MetaHumanHairSimulation> make_simulation() {
	PackedVector3Array rest;
	PackedInt32Array bones;
	PackedFloat32Array weights;
	for (int g = 0; g < GUIDES; g++) {
		for (int p = 0; p < POINTS; p++) {
			rest.push_back(Vector3(0.02 * g, 1.7, 0.03 * p));
		}
		for (int k = 0; k < 4; k++) {
			bones.push_back(0);
			weights.push_back(k == 0 ? 1.0f : 0.0f);
		}
	}
	Ref<MetaHumanHairSimulation> simulation;
	simulation.instantiate();
	simulation->set_point_count(POINTS);
	simulation->set_rest_points(rest);
	simulation->set_root_bones(bones);
	simulation->set_root_weights(weights);
	return simulation;
}

inline Vector<Transform3D> bone_rests() {
	Vector<Transform3D> rests;
	rests.push_back(Transform3D(Basis(), Vector3(0, 1.6, 0)));
	return rests;
}

struct Character {
	Node3D *root = nullptr;
	Skeleton3D *skeleton = nullptr;
	MeshInstance3D *mesh = nullptr;
	MetaHumanHairSimulator *hair = nullptr;

	explicit Character(const Ref<MetaHumanHairSimulation> &p_simulation) {
		root = memnew(Node3D);
		skeleton = memnew(Skeleton3D);
		skeleton->add_bone("head");
		skeleton->set_bone_rest(0, bone_rests()[0]);
		skeleton->reset_bone_poses();
		root->add_child(skeleton);
		mesh = memnew(MeshInstance3D);
		mesh->set_name("Hair");
		Ref<BoxMesh> box;
		box.instantiate();
		mesh->set_mesh(box);
		Ref<ShaderMaterial> material;
		material.instantiate();
		mesh->set_surface_override_material(0, material);
		skeleton->add_child(mesh);
		hair = memnew(MetaHumanHairSimulator);
		hair->set_simulation(p_simulation);
		TypedArray<NodePath> meshes;
		meshes.push_back(NodePath("../Hair"));
		hair->set_hair_meshes(meshes);
		skeleton->add_child(hair);
		SceneTree::get_singleton()->get_root()->add_child(root);
	}

	// Frames of a sixtieth, each waiting for the worker so that the counts are exact.
	void run(int p_frames, double p_delta = 1.0 / 60.0) {
		for (int i = 0; i < p_frames; i++) {
			SceneTree::get_singleton()->process(p_delta);
			hair->get_max_offset();
		}
	}

	~Character() {
		memdelete(root);
	}
};

TEST_CASE("[SceneTree][MetaHuman] Hair simulation: the groomed shape at rest, the step cap and resting") {
	Character character(make_simulation());
	// The guides stick out level, so gravity would bend them: the groom already includes it.
	character.run(3);
	CHECK_MESSAGE(character.hair->get_max_offset() < 0.001, "Idle hair keeps its groomed shape.");
	// Hair at rest on a character that does not move stops being stepped and uploaded.
	character.run(20);
	const uint64_t steps = character.hair->get_steps_run();
	const uint64_t uploads = character.hair->get_uploads();
	character.run(20);
	CHECK(character.hair->get_steps_run() == steps);
	CHECK(character.hair->get_uploads() == uploads);
	// It wakes when the head tilts, and a long frame owes no more than a sixtieth of a second.
	character.skeleton->set_bone_pose_rotation(0, Quaternion(Vector3(1, 0, 0), 0.6));
	// (The pose change and the frame's time each update the skeleton; the second frame takes what
	// the first could not.)
	character.run(1, 0.5);
	character.run(1, 0.0);
	CHECK(character.hair->get_steps_run() == steps + 2);
	character.run(60);
	CHECK(character.hair->get_max_offset() > 0.001);
}

// What the hair meshes are drawn with must be a shape the solver could have made: the segments keep
// their lengths, and the hair goes toward the world's down, not out sideways as a fan (task 1086).
TEST_CASE("[SceneTree][MetaHuman] Hair simulation: a tilted head swings the hair without stretching it") {
	const Ref<MetaHumanHairSimulation> simulation = make_simulation();
	const PackedVector3Array rest = simulation->get_rest_points();
	Character character(simulation);
	character.run(3);
	const Vector3 axes[] = { Vector3(1, 0, 0), Vector3(0, 0, 1) };
	for (const Vector3 &axis : axes) {
		for (const float angle : { -0.6f, 0.6f }) {
			character.skeleton->set_bone_pose_rotation(0, Quaternion(axis, angle));
			character.run(180);
			const PackedVector3Array offsets = character.hair->get_guide_offsets();
			REQUIRE(offsets.size() == GUIDES * POINTS);
			const Transform3D skin = character.skeleton->get_bone_global_pose(0) * bone_rests()[0].affine_inverse();
			float shortest = 1.0;
			float longest = 1.0;
			// The groom's own down, turned with the head: what moves hair is the world's down less it.
			const Vector3 pull = Vector3(0, -1, 0) - skin.basis.xform(Vector3(0, -1, 0));
			float least_swing = 1.0;
			for (int i = 0; i < offsets.size(); i++) {
				if (i % POINTS == 0) {
					continue;
				}
				const Vector3 shown = skin.xform(rest[i]) + offsets[i];
				const Vector3 above = skin.xform(rest[i - 1]) + offsets[i - 1];
				const float ratio = shown.distance_to(above) / rest[i].distance_to(rest[i - 1]);
				shortest = MIN(shortest, ratio);
				longest = MAX(longest, ratio);
				if (i % POINTS == POINTS - 1) {
					least_swing = MIN(least_swing, (float)offsets[i].dot(pull.normalized()));
				}
			}
			INFO("axis ", String(axis), " angle ", angle, " segments ", shortest, " to ", longest, " swing ", least_swing);
			CHECK(shortest > 0.95);
			CHECK(longest < 1.05);
			// The guides along the pitch axis' plane swing; none swings against the pull.
			CHECK(least_swing > -0.001);
		}
	}
}

TEST_CASE("[SceneTree][MetaHuman] Hair simulation: nothing is stepped for hair nobody can see") {
	Character character(make_simulation());
	Camera3D *camera = memnew(Camera3D);
	SceneTree::get_singleton()->get_root()->add_child(camera);
	camera->set_position(Vector3(0, 1.7, 1.0));
	camera->make_current();

	// Keeps the hair moving, so that resting cannot be what stops the steps.
	float angle = 0.0;
	const auto steps_of = [&]() {
		const uint64_t before = character.hair->get_steps_run();
		for (int i = 0; i < 4; i++) {
			angle += 0.05;
			character.skeleton->set_bone_pose_rotation(0, Quaternion(Vector3(0, 1, 0), angle));
			character.run(1);
		}
		return character.hair->get_steps_run() - before;
	};
	CHECK(steps_of() >= 6);

	// (The level of detail is off: far off, hair is stepped half as often.)
	character.hair->set_lod_distance(0.0);
	camera->set_position(Vector3(0, 1.7, 10.0));
	CHECK(steps_of() == 0);
	CHECK(character.hair->get_max_offset() == 0.0);
	character.hair->set_simulation_distance(0.0);
	CHECK(steps_of() >= 6);
	character.hair->set_simulation_distance(3.5);
	camera->set_position(Vector3(0, 1.7, 1.0));
	CHECK(steps_of() >= 6);

	// Behind the camera.
	camera->set_rotation(Vector3(0, Math::PI, 0));
	CHECK(steps_of() == 0);
	character.hair->set_cull_off_screen(false);
	CHECK(steps_of() >= 6);
	character.hair->set_cull_off_screen(true);
	camera->set_rotation(Vector3());

	character.mesh->set_visible(false);
	CHECK(steps_of() == 0);

	memdelete(camera);
}

TEST_CASE("[SceneTree][MetaHuman] Hair simulation: a jump carries the hair, and reset() is free") {
	Character character(make_simulation());
	character.run(5);

	character.root->set_position(Vector3(5, 0, 0));
	character.run(1);
	CHECK(character.hair->get_max_offset() < 0.001);
	character.root->set_rotation(Vector3(0, Math::PI, 0));
	character.run(1);
	CHECK(character.hair->get_max_offset() < 0.001);

	// The control: with no jump detection the hair is left behind.
	character.hair->set_teleport_distance(0.0);
	character.hair->set_teleport_angle(0.0);
	character.root->set_position(Vector3(10, 0, 0));
	character.run(1);
	CHECK(character.hair->get_max_offset() > 1.0);

	const uint64_t steps = character.hair->get_steps_run();
	character.hair->reset();
	CHECK(character.hair->get_max_offset() == 0.0);
	character.run(1);
	CHECK(character.hair->get_steps_run() - steps <= 2);
	CHECK(character.hair->get_max_offset() < 0.001);

	// teleport() carries the hair whatever the distance.
	character.root->set_position(Vector3(10.1, 0, 0));
	character.hair->teleport();
	character.run(1);
	CHECK(character.hair->get_max_offset() < 0.001);
}

TEST_CASE("[SceneTree][MetaHuman] Hair simulation: a material the game puts on the hair follows too") {
	Character character(make_simulation());
	character.run(2);
	Ref<ShaderMaterial> first = character.mesh->get_surface_override_material(0);
	CHECK(first->get_shader_parameter("guide_offsets").get_type() == Variant::OBJECT);
	CHECK(int(first->get_shader_parameter("guide_point_count")) == POINTS);

	Ref<ShaderMaterial> restyled;
	restyled.instantiate();
	character.mesh->set_surface_override_material(0, restyled);
	character.run(1);
	Ref<ShaderMaterial> bound = character.mesh->get_surface_override_material(0);
	CHECK(bound != restyled);
	CHECK(bound->get_shader_parameter("guide_offsets") == first->get_shader_parameter("guide_offsets"));

	character.mesh->set_material_override(restyled);
	character.run(1);
	bound = character.mesh->get_material_override();
	CHECK(bound != restyled);
	CHECK(bound->get_shader_parameter("guide_offsets") == first->get_shader_parameter("guide_offsets"));

	// A change to the source afterwards arrives with rebind_materials().
	restyled->set_meta("look", 5);
	character.hair->rebind_materials();
	bound = character.mesh->get_material_override();
	CHECK(bound != restyled);
	CHECK(int(bound->get_meta("look", 0)) == 5);
}

// Past lod_distance, as the camera sees it, a quarter of the guides are stepped half as often.
TEST_CASE("[SceneTree][MetaHuman] Hair simulation: less is worked out for hair far off") {
	Character character(make_simulation());
	Camera3D *camera = memnew(Camera3D);
	SceneTree::get_singleton()->get_root()->add_child(camera);
	camera->set_position(Vector3(0, 1.7, 1.0));
	camera->make_current();
	character.hair->set_simulation_distance(0.0);
	// Screen distances go with the view's size: take it out of the test.
	const float view = 1080.0f / camera->get_viewport()->get_camera_rect_size().height;

	float angle = 0.0;
	const auto steps_of = [&]() {
		const uint64_t before = character.hair->get_steps_run();
		for (int i = 0; i < 4; i++) {
			angle += 0.05;
			character.skeleton->set_bone_pose_rotation(0, Quaternion(Vector3(0, 1, 0), angle));
			character.run(1);
		}
		return character.hair->get_steps_run() - before;
	};
	character.hair->set_lod_distance(3.0 * view);
	CHECK(steps_of() >= 6);
	camera->set_position(Vector3(0, 1.7, 6.0));
	steps_of();
	const uint64_t far_off = steps_of();
	CHECK(far_off >= 3);
	CHECK(far_off <= 4);
	character.hair->set_lod_distance(0.0);
	steps_of();
	CHECK(steps_of() >= 6);

	memdelete(camera);
}

// Hair that is not simulated is the groomed shape, which needs no work each frame.
TEST_CASE("[SceneTree][MetaHuman] Hair simulation: switched off, no work is handed to the worker") {
	Character character(make_simulation());
	character.run(2);
	character.hair->set_wind(Vector3(0, -30, 0));
	character.run(60);
	REQUIRE(character.hair->get_max_offset() > 0.005);

	character.hair->set_simulating(false);
	character.run(1);
	CHECK(character.hair->get_max_offset() == 0.0);
	const PackedVector3Array offsets = character.hair->get_guide_offsets();
	REQUIRE(offsets.size() == GUIDES * POINTS);
	for (const Vector3 &offset : offsets) {
		CHECK(offset == Vector3());
	}
	const uint64_t runs = character.hair->get_runs_submitted();
	const uint64_t uploads = character.hair->get_uploads();
	for (int i = 0; i < 20; i++) {
		character.skeleton->set_bone_pose_rotation(0, Quaternion(Vector3(1, 0, 0), 0.03 * i));
		character.run(1);
	}
	CHECK(character.hair->get_runs_submitted() == runs);
	CHECK(character.hair->get_uploads() == uploads);

	// On again, it starts from the groomed shape and is stepped.
	const uint64_t steps = character.hair->get_steps_run();
	character.hair->set_simulating(true);
	character.run(60);
	CHECK(character.hair->get_steps_run() > steps);
	CHECK(character.hair->get_max_offset() > 0.005);
}

// How far the hair gets under a wind that presses it downwards, with the given collider under it.
inline float windblown_offset(bool p_collider, float p_radius) {
	Ref<MetaHumanHairSimulation> simulation = make_simulation();
	if (p_collider) {
		// A wide bar running left to right, its ends far from the hair, whose top lies 1 cm under
		// the strands.
		PackedInt32Array bones;
		bones.push_back(0);
		PackedVector3Array a;
		a.push_back(Vector3(-1.0, -0.4, 0.12));
		PackedVector3Array b;
		b.push_back(Vector3(1.0, -0.4, 0.12));
		PackedFloat32Array radii;
		radii.push_back(p_radius);
		simulation->set_collider_bones(bones);
		simulation->set_collider_offsets(a);
		simulation->set_collider_tails(b);
		simulation->set_collider_radii(radii);
	}
	Character character(simulation);
	character.run(2);
	character.hair->set_wind(Vector3(0, -30, 0));
	character.run(90);
	return character.hair->get_max_offset();
}

TEST_CASE("[SceneTree][MetaHuman] Hair simulation: capsule colliders") {
	const float free = windblown_offset(false, 0.0);
	CHECK(free > 0.01);
	CHECK(windblown_offset(true, 0.49) < free * 0.7);
}

} // namespace TestMetaHumanHair
