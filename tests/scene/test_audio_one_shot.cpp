/**************************************************************************/
/*  test_audio_one_shot.cpp                                               */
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

TEST_FORCE_LINK(test_audio_one_shot)

#include "core/object/message_queue.h"
#include "scene/2d/audio_stream_player_2d.h"
#include "scene/2d/node_2d.h"
#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/node_3d.h"
#endif // _3D_DISABLED
#include "scene/audio/audio_one_shot_settings.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_server.h"

namespace TestAudioOneShot {

class OneShotFromReady : public Node2D {
	GDCLASS(OneShotFromReady, Node2D);

public:
	Ref<AudioStream> stream;
	AudioStreamPlayer2D *player = nullptr;

	void _notification(int p_what) {
		if (p_what == NOTIFICATION_READY) {
			// The parent is busy readying its children here: add_child() on it would fail.
			Ref<AudioOneShotSettings> settings;
			settings.instantiate();
			settings->set_follow(true);
			player = Object::cast_to<Node2D>(get_parent())->play_audio_one_shot(stream, SNAME("Master"), Variant(), settings);
		}
	}
};

// [SceneTree] tests get no AudioServer (test_main.cpp sets one up for [Audio] only): a dummy one, as [Audio] makes.
struct DummyAudioServer {
	AudioServer *server = nullptr;
	DummyAudioServer() {
		if (AudioServer::get_singleton()) {
			return;
		}
		AudioDriverManager::initialize(AudioDriverManager::get_driver_count() - 1);
		server = memnew(AudioServer);
		server->init();
	}
	~DummyAudioServer() {
		if (server) {
			server->finish();
			memdelete(server);
		}
	}
};

static Ref<AudioStreamWAV> _make_stream() {
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	Vector<uint8_t> data;
	data.resize(4410 * 2);
	data.fill(0);
	wav->set_data(data);
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	return wav;
}

TEST_CASE("[SceneTree][AudioOneShot] 2D: CanvasItem.play_audio_one_shot()") {
	DummyAudioServer audio;
	if (AudioServer::get_singleton()->get_bus_index(SNAME("Effects")) < 0) {
		AudioServer::get_singleton()->add_bus();
		AudioServer::get_singleton()->set_bus_name(AudioServer::get_singleton()->get_bus_count() - 1, "Effects");
	}
	Window *root = SceneTree::get_singleton()->get_root();
	Ref<AudioStreamWAV> stream = _make_stream();
	Node2D *holder = memnew(Node2D);
	holder->set_position(Vector2(100, 0));
	root->add_child(holder);
	Node2D *caller = memnew(Node2D);
	caller->set_position(Vector2(20, 50));
	holder->add_child(caller);

	SUBCASE("Only the stream is needed: at the caller's position, under the viewport, on Master, with the player's defaults") {
		AudioStreamPlayer2D *player = caller->play_audio_one_shot(stream, SNAME("Master"), Variant(), Ref<AudioOneShotSettings>());
		REQUIRE(player);
		CHECK(player->get_parent() == root);
		CHECK(player->get_global_position().is_equal_approx(Vector2(120, 50)));
		CHECK(player->get_stream() == stream);
		CHECK(player->get_bus() == SNAME("Master"));
		CHECK(player->get_volume_db() == 0.0f);
		CHECK(player->get_pitch_scale() == 1.0f);
		CHECK(player->get_max_distance() == doctest::Approx(2000.0f));
		CHECK(player->is_playing());
		// It outlives the caller, and frees itself when it finishes.
		memdelete(holder);
		holder = nullptr;
		CHECK(ObjectDB::get_instance(player->get_instance_id()) == player);
		player->emit_signal(SceneStringName(finished));
		CHECK(player->is_queued_for_deletion());
		memdelete(player);
	}

	SUBCASE("A bus by name, a position, and settings") {
		Ref<AudioOneShotSettings> settings;
		settings.instantiate();
		settings->set_volume_db(-6);
		settings->set_pitch_scale(1.5);
		settings->set_max_distance(500);
		settings->set_attenuation(2);
		settings->set_panning_strength(0.5);
		settings->set_area_mask(4);
		AudioStreamPlayer2D *player = caller->play_audio_one_shot(stream, SNAME("Effects"), Vector2(-30, 7), settings);
		REQUIRE(player);
		CHECK(player->get_bus() == SNAME("Effects"));
		CHECK(player->get_global_position().is_equal_approx(Vector2(-30, 7)));
		CHECK(player->get_volume_db() == doctest::Approx(-6.0f));
		CHECK(player->get_pitch_scale() == doctest::Approx(1.5f));
		CHECK(player->get_max_distance() == doctest::Approx(500.0f));
		CHECK(player->get_attenuation() == doctest::Approx(2.0f));
		CHECK(player->get_panning_strength() == doctest::Approx(0.5f));
		CHECK(player->get_area_mask() == 4);
		memdelete(player);
	}

	SUBCASE("Random volume and pitch stay in their ranges, and vary") {
		Ref<AudioOneShotSettings> settings;
		settings.instantiate();
		settings->set_random_pitch(2.0);
		settings->set_random_volume_offset_db(3.0);
		bool pitch_varies = false;
		bool volume_varies = false;
		for (int i = 0; i < 40; i++) {
			const float pitch = settings->pick_pitch_scale();
			const float volume = settings->pick_volume_db();
			CHECK((pitch >= 0.5f - 1e-4f && pitch <= 2.0f + 1e-4f));
			CHECK((volume >= -3.0f && volume <= 3.0f));
			pitch_varies = pitch_varies || !Math::is_equal_approx(pitch, 1.0f);
			volume_varies = volume_varies || !Math::is_zero_approx(volume);
		}
		CHECK(pitch_varies);
		CHECK(volume_varies);
	}

	SUBCASE("Following the caller") {
		Ref<AudioOneShotSettings> settings;
		settings.instantiate();
		settings->set_follow(true);
		AudioStreamPlayer2D *player = caller->play_audio_one_shot(stream, SNAME("Master"), Variant(), settings);
		REQUIRE(player);
		CHECK(player->get_parent() == caller);
		CHECK(player->get_position().is_zero_approx());
		AudioStreamPlayer2D *placed = caller->play_audio_one_shot(stream, SNAME("Master"), Vector2(0, 0), settings);
		CHECK(placed->get_global_position().is_zero_approx());
		caller->set_position(Vector2(400, 400));
		CHECK(player->get_global_position().is_equal_approx(Vector2(500, 400)));
	}

	SUBCASE("A caller that runs while the game is paused makes a sound that does too") {
		holder->set_process_mode(Node::PROCESS_MODE_ALWAYS);
		AudioStreamPlayer2D *player = caller->play_audio_one_shot(stream, SNAME("Master"), Variant(), Ref<AudioOneShotSettings>());
		CHECK(player->get_process_mode() == Node::PROCESS_MODE_ALWAYS);
		memdelete(player);
		holder->set_process_mode(Node::PROCESS_MODE_INHERIT);
		player = caller->play_audio_one_shot(stream, SNAME("Master"), Variant(), Ref<AudioOneShotSettings>());
		CHECK(player->get_process_mode() == Node::PROCESS_MODE_INHERIT);
		memdelete(player);
	}

	SUBCASE("A sound from a HUD in a CanvasLayer plays where the HUD shows it") {
		CanvasLayer *layer = memnew(CanvasLayer);
		root->add_child(layer);
		Node2D *hud = memnew(Node2D);
		hud->set_position(Vector2(10, 10));
		layer->add_child(hud);
		root->set_canvas_transform(Transform2D(0, Vector2(-1000, 0))); // A camera scrolled 1000 px right.
		AudioStreamPlayer2D *player = hud->play_audio_one_shot(stream, SNAME("Master"), Variant(), Ref<AudioOneShotSettings>());
		CHECK(player->get_global_position().is_equal_approx(Vector2(1010, 10)));
		root->set_canvas_transform(Transform2D());
		memdelete(player);
		memdelete(layer);
	}

	SUBCASE("From a _ready(), while the parent is busy with its children, it is added at the end of the frame") {
		// A new subtree: its root readies its children while blocked, and one of them makes a sound on it.
		Node2D *subtree = memnew(Node2D);
		OneShotFromReady *child = memnew(OneShotFromReady);
		child->stream = stream;
		subtree->add_child(child);
		caller->add_child(subtree);
		REQUIRE(child->player);
		CHECK(child->player->get_parent() == nullptr);
		MessageQueue::get_singleton()->flush();
		CHECK(child->player->get_parent() == subtree);
		CHECK(child->player->is_playing());
	}

	SUBCASE("Bad calls") {
		ERR_PRINT_OFF;
		CHECK(caller->play_audio_one_shot(Ref<AudioStream>(), SNAME("Master"), Variant(), Ref<AudioOneShotSettings>()) == nullptr);
		CHECK(caller->play_audio_one_shot(stream, SNAME("Master"), Vector3(), Ref<AudioOneShotSettings>()) == nullptr);
		Node2D *outside = memnew(Node2D);
		CHECK(outside->play_audio_one_shot(stream, SNAME("Master"), Variant(), Ref<AudioOneShotSettings>()) == nullptr);
		ERR_PRINT_ON;
		memdelete(outside);
	}

	if (holder) {
		memdelete(holder);
	}
}

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][AudioOneShot] 3D: Node3D.play_audio_one_shot()") {
	DummyAudioServer audio;
	if (AudioServer::get_singleton()->get_bus_index(SNAME("Effects")) < 0) {
		AudioServer::get_singleton()->add_bus();
		AudioServer::get_singleton()->set_bus_name(AudioServer::get_singleton()->get_bus_count() - 1, "Effects");
	}
	Window *root = SceneTree::get_singleton()->get_root();
	Ref<AudioStreamWAV> stream = _make_stream();
	Node3D *holder = memnew(Node3D);
	holder->set_position(Vector3(1, 2, 3));
	root->add_child(holder);
	Node3D *caller = memnew(Node3D);
	caller->set_position(Vector3(0, 0, 10));
	holder->add_child(caller);

	SUBCASE("Only the stream is needed") {
		AudioStreamPlayer3D *player = caller->play_audio_one_shot(stream, SNAME("Master"), Variant(), Ref<AudioOneShotSettings>());
		REQUIRE(player);
		CHECK(player->get_parent() == root);
		CHECK(player->get_global_position().is_equal_approx(Vector3(1, 2, 13)));
		CHECK(player->get_bus() == SNAME("Master"));
		CHECK(player->get_unit_size() == doctest::Approx(10.0f));
		CHECK(player->get_max_distance() == 0.0f);
		CHECK(player->get_attenuation_model() == AudioStreamPlayer3D::ATTENUATION_INVERSE_DISTANCE);
		CHECK(player->is_playing());
		player->emit_signal(SceneStringName(finished));
		CHECK(player->is_queued_for_deletion());
		memdelete(player);
	}

	SUBCASE("A bus, a position, settings, and following") {
		Ref<AudioOneShotSettings> settings;
		settings.instantiate();
		settings->set_unit_size(3);
		settings->set_max_db(-2);
		settings->set_max_distance(40);
		settings->set_attenuation_model(AudioStreamPlayer3D::ATTENUATION_LOGARITHMIC);
		AudioStreamPlayer3D *player = caller->play_audio_one_shot(stream, SNAME("Effects"), Vector3(5, 0, 0), settings);
		REQUIRE(player);
		CHECK(player->get_bus() == SNAME("Effects"));
		CHECK(player->get_global_position().is_equal_approx(Vector3(5, 0, 0)));
		CHECK(player->get_unit_size() == doctest::Approx(3.0f));
		CHECK(player->get_max_db() == doctest::Approx(-2.0f));
		CHECK(player->get_max_distance() == doctest::Approx(40.0f));
		CHECK(player->get_attenuation_model() == AudioStreamPlayer3D::ATTENUATION_LOGARITHMIC);
		memdelete(player);

		settings->set_follow(true);
		player = caller->play_audio_one_shot(stream, SNAME("Master"), Variant(), settings);
		CHECK(player->get_parent() == caller);
		caller->set_position(Vector3(0, 0, 20));
		CHECK(player->get_global_position().is_equal_approx(Vector3(1, 2, 23)));
	}

	memdelete(holder);
}
#endif // _3D_DISABLED

} // namespace TestAudioOneShot
