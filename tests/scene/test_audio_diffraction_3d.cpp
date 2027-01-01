/**************************************************************************/
/*  test_audio_diffraction_3d.cpp                                         */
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

TEST_FORCE_LINK(test_audio_diffraction_3d)

#if !defined(PHYSICS_3D_DISABLED) && !defined(_3D_DISABLED)

#include "scene/3d/audio_occlusion_tracer.h"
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

namespace TestAudioDiffraction3D {

// [SceneTree] tests get no AudioServer: a dummy one, as [Audio] tests have.
struct Audio {
	Audio() {
		AudioDriverManager::initialize(AudioDriverManager::get_driver_count() - 1);
		memnew(AudioServer);
		AudioServer::get_singleton()->init();
		AudioServer::get_singleton()->set_occlusion_enabled(true);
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

TEST_CASE("[SceneTree][AudioDiffraction] A sound out of sight through a doorway is heard from the door") {
	Audio audio;
	REQUIRE(AudioServer::get_singleton()->is_occlusion_active());
	Window *root = SceneTree::get_singleton()->get_root();
	const bool was_listener = root->is_audio_listener_3d();
	root->set_as_audio_listener_3d(true);
	Node3D *world = memnew(Node3D);
	root->add_child(world);

	// A porch and a hall with a doorway in the wall between, to the listener's right.
	add_box(world, Vector3(-8, -0.3f, -8), Vector3(8, 0, 4));
	add_box(world, Vector3(-8, 0, -1.3f), Vector3(1.4f, 3, -1.0f));
	add_box(world, Vector3(2.6f, 0, -1.3f), Vector3(8, 3, -1.0f));
	add_box(world, Vector3(1.4f, 2.1f, -1.3f), Vector3(2.6f, 3, -1.0f));
	add_box(world, Vector3(-8, 3, -8), Vector3(8, 3.3f, 4));
	add_box(world, Vector3(-8.3f, 0, -8), Vector3(-7.9f, 3, 4));
	add_box(world, Vector3(7.9f, 0, -8), Vector3(8.3f, 3, 4));

	Camera3D *camera = memnew(Camera3D);
	world->add_child(camera);
	camera->set_position(Vector3(0, 1.6f, 0));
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
	player->set_position(Vector3(-1.0f, 1.2f, -4));
	player->play();

	AudioServer::get_singleton()->set_diffraction_enabled(false);
	run(0.5);
	const float wall_gain = player->get_occlusion_gain();
	const float wall_cutoff = player->get_occlusion_cutoff_frequency();
	// Off: the wall's material and nothing else, to the bit.
	CHECK(wall_gain == AudioOcclusion::quantize_gain(AcousticMaterial::DEFAULT_TRANSMISSION));
	CHECK(wall_cutoff == doctest::Approx(AudioOcclusion::quantize_cutoff(AcousticMaterial::DEFAULT_CUTOFF_FREQUENCY)));
	CHECK(player->get_diffraction_direction() == Vector3());
	CHECK((int)AudioServer::get_singleton()->get_occlusion_stats()["searches"] == 0);

	AudioServer::get_singleton()->set_diffraction_enabled(true);
	int rays = 0;
	for (int i = 0; i < 60; i++) {
		run(1.0 / 60.0);
		rays = MAX(rays, (int)AudioServer::get_singleton()->get_occlusion_stats()["rays"]);
	}
	const Vector3 heard = player->get_diffraction_direction();
	MESSAGE(PhysicsServer3D::get_singleton()->get_class(), ": wall ", wall_gain, " at ", wall_cutoff, " Hz, with the doorway ", player->get_occlusion_gain(), " at ", player->get_occlusion_cutoff_frequency(), " Hz, heard from ", heard, ", up to ", rays, " rays in a frame");
	CHECK(player->get_occlusion_gain() * player->get_occlusion_low_frequency_gain() + 0.01f * player->get_occlusion_cutoff_frequency() / wall_cutoff > wall_gain);
	CHECK(player->get_occlusion_cutoff_frequency() > wall_cutoff);
	// The door is to the right, the sound itself to the left. Through this wall much still arrives, so it is heard from
	// between the two; through a solid one, from the door.
	CHECK(heard.x > (player->get_position() - camera->get_position()).normalized().x + 0.08f);

	Ref<AcousticMaterial> solid;
	solid.instantiate();
	solid->set_transmission(0.03f);
	solid->set_cutoff_frequency(500.0f);
	AudioServer::get_singleton()->set_occlusion_default_material(solid);
	run(2.0);
	MESSAGE("through a solid wall: ", player->get_occlusion_gain(), " at ", player->get_occlusion_cutoff_frequency(), " Hz, heard from ", player->get_diffraction_direction());
	CHECK(player->get_diffraction_direction().x > 0.5f);
	CHECK(player->get_occlusion_gain() * player->get_occlusion_low_frequency_gain() > solid->get_transmission() * 2);

	// A wall the bass gets through: the player is told of the third band, in the engine and out of it again.
	AudioServer::get_singleton()->set_diffraction_enabled(false);
	solid->set_low_frequency_transmission(0.3f);
	AudioServer::get_singleton()->set_occlusion_default_material(solid);
	run(2.0);
	CHECK(player->get_occlusion_low_frequency_gain() > 4.0f);
	CHECK(player->get_occlusion_gain() * player->get_occlusion_low_frequency_gain() == doctest::Approx(0.3f).epsilon(0.1));
	AudioServer::get_singleton()->set_diffraction_enabled(true);

	// Walking into sight of the sound, through the doorway: it is heard straight again, and nothing is searched.
	camera->set_position(Vector3(2.0f, 1.6f, -3));
	run(1.5);
	CHECK(player->get_occlusion_gain() == 1.0f);
	CHECK(player->get_diffraction_direction() == Vector3());
	int searches = 0;
	for (int i = 0; i < 60; i++) {
		run(1.0 / 60.0);
		searches += (int)AudioServer::get_singleton()->get_occlusion_stats()["searches"];
	}
	CHECK(searches == 0);

	memdelete(world);
	root->set_as_audio_listener_3d(was_listener);
}

} // namespace TestAudioDiffraction3D

#endif // !PHYSICS_3D_DISABLED && !_3D_DISABLED
