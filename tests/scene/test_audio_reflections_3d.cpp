/**************************************************************************/
/*  test_audio_reflections_3d.cpp                                         */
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

TEST_FORCE_LINK(test_audio_reflections_3d)

#if !defined(PHYSICS_3D_DISABLED) && !defined(_3D_DISABLED)

#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/acoustic_material.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_server.h"
#include "servers/physics_3d/physics_server_3d.h"

namespace TestAudioReflections3D {

// [SceneTree] tests get no AudioServer: a dummy one, as [Audio] tests have.
struct Audio {
	Audio() {
		AudioDriverManager::initialize(AudioDriverManager::get_driver_count() - 1);
		memnew(AudioServer);
		AudioServer::get_singleton()->init();
		AudioServer::get_singleton()->set_early_reflections_enabled(true);
	}
	~Audio() {
		AudioServer::get_singleton()->finish();
		memdelete(AudioServer::get_singleton());
	}
};

static void add_box(Node *p_parent, const Vector3 &p_min, const Vector3 &p_max) {
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_position((p_min + p_max) * 0.5f);
	CollisionShape3D *collision = memnew(CollisionShape3D);
	Ref<BoxShape3D> shape;
	shape.instantiate();
	shape->set_size(p_max - p_min);
	collision->set_shape(shape);
	body->add_child(collision);
	p_parent->add_child(body);
}

static void run(double p_seconds) {
	const double step = 1.0 / 60.0;
	for (int i = 0; i < (int)Math::round(p_seconds / step); i++) {
		PhysicsServer3D::get_singleton()->step(step);
		PhysicsServer3D::get_singleton()->flush_queries();
		SceneTree::get_singleton()->physics_process(step);
		SceneTree::get_singleton()->process(step);
	}
}

TEST_CASE("[SceneTree][AudioReflections] A sound in a room gets the echoes off its walls, and none when switched off") {
	Audio audio;
	REQUIRE(AudioServer::get_singleton()->is_early_reflections_active());
	Window *root = SceneTree::get_singleton()->get_root();
	const bool was_listener = root->is_audio_listener_3d();
	root->set_as_audio_listener_3d(true);
	Node3D *world = memnew(Node3D);
	root->add_child(world);

	// A room 6 x 3 x 5 m.
	add_box(world, Vector3(-3.3f, -0.3f, -2.8f), Vector3(3.3f, 0, 2.8f));
	add_box(world, Vector3(-3.3f, 3, -2.8f), Vector3(3.3f, 3.3f, 2.8f));
	add_box(world, Vector3(-3.3f, 0, -2.5f), Vector3(-3, 3, 2.5f));
	add_box(world, Vector3(3, 0, -2.5f), Vector3(3.3f, 3, 2.5f));
	add_box(world, Vector3(-3, 0, -2.8f), Vector3(3, 3, -2.5f));
	add_box(world, Vector3(-3, 0, 2.5f), Vector3(3, 3, 2.8f));

	Camera3D *camera = memnew(Camera3D);
	world->add_child(camera);
	camera->set_position(Vector3(-1.5f, 1.6f, 0.2f));
	camera->make_current();

	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	Vector<uint8_t> data;
	data.resize(44100 * 2 * 30);
	data.fill(0);
	wav->set_data(data);
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	AudioStreamPlayer3D *player = memnew(AudioStreamPlayer3D);
	player->set_stream(wav);
	world->add_child(player);
	player->set_position(Vector3(1.0f, 1.2f, -0.7f));
	player->play();

	run(0.5);
	PhysicsServer3D *physics = PhysicsServer3D::get_singleton();
	const TypedArray<Dictionary> echoes = player->get_early_reflections();
	CHECK(echoes.size() == 6);
	int below = 0;
	for (int i = 0; i < echoes.size(); i++) {
		const Dictionary echo = echoes[i];
		CHECK((float)echo["delay"] > 0.0f);
		CHECK((float)echo["gain"] > 0.0f);
		CHECK((float)echo["gain"] < 1.0f);
		if (((Vector3)echo["image"]).distance_to(Vector3(1.0f, -1.2f, -0.7f)) < 0.01f) {
			below++;
		}
	}
	CHECK(below == 1);
	const Dictionary stats = AudioServer::get_singleton()->get_early_reflection_stats();
	CHECK((int)stats["sounds"] == 1);
	CHECK((int)stats["taps"] == 6);
	MESSAGE(physics->get_class(), ": ", (int)stats["rays"], " rays, ", (int)stats["usec"], " us");

	player->set_use_early_reflections(false);
	run(0.2);
	CHECK(player->get_early_reflections().is_empty());
	player->set_use_early_reflections(true);
	run(0.2);
	CHECK(player->get_early_reflections().size() == 6);
	AudioServer::get_singleton()->set_early_reflections_enabled(false);
	run(0.2);
	CHECK(player->get_early_reflections().is_empty());

	memdelete(world);
	root->set_as_audio_listener_3d(was_listener);
}

} // namespace TestAudioReflections3D

#endif // !PHYSICS_3D_DISABLED && !_3D_DISABLED
