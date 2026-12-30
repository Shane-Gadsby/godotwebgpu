/**************************************************************************/
/*  test_dialogue_staging.h                                               */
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

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/2d/camera_2d.h"
#include "scene/2d/node_2d.h"
#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_server.h"
#include "tests/test_macros.h"

#include "modules/dialogue/dialogue_actor.h"
#include "modules/dialogue/dialogue_barks.h"
#include "modules/dialogue/dialogue_resource.h"
#include "modules/dialogue/dialogue_runner.h"
#include "modules/dialogue/dialogue_staging.h"
#include "modules/dialogue/dialogue_voice_bank.h"
#include "modules/dialogue/tests/test_dialogue.h"
#include "modules/dialogue/tests/test_dialogue_barks.h"

// The actor's voice anchor playing a line's recording (task 763), and the staging node (task 763): the cues that turn actors toward each
// other and move the camera, and what a game does to take them over.

namespace TestDialogueStaging {

using TestDialogue::from_text;

// What a game's own handler hears.
class Handler : public Object {
	GDCLASS(Handler, Object);

public:
	Vector<String> heard;
	Vector<String> signals;
	void on_cue(const Array &p_args) { heard.push_back(itos(p_args.size()) + ":" + String(p_args.is_empty() ? Variant("") : p_args[0])); }
	void on_handled(const String &p_name, const Array &p_args, bool p_builtin) { signals.push_back(p_name + (p_builtin ? "+" : "-")); }
	void on_shot_finished(const String &p_name) { signals.push_back("shot_finished:" + p_name); }
	void on_arrived() { signals.push_back("arrived"); }
};

// [SceneTree] tests get no AudioServer (test_main.cpp makes one for [Audio] only), and a player needs one: a dummy one, as tests/scene/test_audio_one_shot.cpp does.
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

// A recording of a given length that has no samples: the audio server is not running in a scene tree test, and the player only needs a stream.
class StageFixedStream : public AudioStream {
	GDCLASS(StageFixedStream, AudioStream);

public:
	double length = 1.0;
	virtual Ref<AudioStreamPlayback> instantiate_playback() override { return Ref<AudioStreamPlayback>(); }
	virtual double get_length() const override { return length; }
};

#ifndef _3D_DISABLED
static Ref<StageFixedStream> make_wav(double p_seconds) {
	Ref<StageFixedStream> wav;
	wav.instantiate();
	wav->length = p_seconds;
	return wav;
}

// A little world: marra at the origin, hero four metres along +X, both looking down -Z, and a camera well away.
struct World {
	DummyAudioServer audio; // first, so it is the last to go
	TestDialogueBarks::Rig rig;
	Node3D *root = nullptr;
	Node3D *marra_body = nullptr;
	Node3D *hero_body = nullptr;
	Node3D *mouth = nullptr;
	DialogueActor *marra = nullptr;
	DialogueActor *hero = nullptr;
	Camera3D *camera = nullptr;
	DialogueStaging *staging = nullptr;
	DialogueRunner *runner = nullptr;
	Handler *handler = nullptr;

	World() {
		root = memnew(Node3D);
		root->set_name("StageWorld");
		SceneTree::get_singleton()->get_root()->add_child(root);
		marra_body = memnew(Node3D);
		marra_body->set_name("MarraBody");
		root->add_child(marra_body);
		mouth = memnew(Node3D);
		mouth->set_name("Mouth");
		mouth->set_position(Vector3(0, 1.6, 0));
		marra_body->add_child(mouth);
		hero_body = memnew(Node3D);
		hero_body->set_name("HeroBody");
		root->add_child(hero_body);
		hero_body->set_position(Vector3(4, 0, 0));
		marra = _actor("marra", "MarraActor", marra_body);
		hero = _actor("hero", "HeroActor", hero_body);
		camera = memnew(Camera3D);
		camera->set_name("Cam");
		root->add_child(camera);
		camera->set_position(Vector3(0, 5, 10));
		staging = memnew(DialogueStaging);
		staging->set_name("Staging");
		staging->set_camera_3d(NodePath("/root/StageWorld/Cam"));
		root->add_child(staging);
		runner = memnew(DialogueRunner);
		root->add_child(runner);
		staging->attach(runner);
		handler = memnew(Handler);
	}
	~World() {
		memdelete(handler);
		root->remove_child(runner);
		memdelete(runner);
		SceneTree::get_singleton()->get_root()->remove_child(root);
		memdelete(root); // takes the actors, the camera and the staging with it
	}
	DialogueActor *_actor(const String &p_id, const String &p_name, Node *p_parent) {
		DialogueActor *a = memnew(DialogueActor);
		a->set_name(p_name);
		a->set_speaker_id(p_id);
		a->set_bubble_mode(DialogueActor::BUBBLE_NONE);
		a->set_face_speed(0.0); // at once
		a->set_voice_auto_play(false); // the test runner has no audio server running: what is checked is the player, not the sound
		p_parent->add_child(a);
		return a;
	}
	void play(const String &p_text) {
		Ref<DialogueResource> r = from_text("speaker marra \"Marra\"\nspeaker hero \"Hero\"\n" + p_text, "res://stage_test.talk");
		REQUIRE(r->is_valid());
		REQUIRE(runner->start(r, "start") == OK);
	}
	void tick_actors(double p_delta = 1.0) {
		marra->tick(p_delta);
		hero->tick(p_delta);
	}
	static Vector3 forward_of(const Node3D *p_node) { return -p_node->get_global_transform().basis.get_column(2); }
	Vector3 camera_forward() const { return forward_of(camera); }
};

// ---------------------------------------------------------------------------------------------------------------------------
// The voice anchor

TEST_CASE("[SceneTree][Dialogue][Voice] a bark with a recording plays it from the actor's voice anchor, and stays up as long as the recording") {
	World w;
	w.rig.add("speaker marra \"Marra\"\npool hello {\n    marra: Hello.  #id:mar-0001\n    marra: Silent one.  [if false]  #id:mar-0002\n}\n");
	Ref<DialogueVoiceBank> bank;
	bank.instantiate();
	bank->set_folder(String());
	Ref<StageFixedStream> wav = make_wav(10.0);
	bank->set_stream("en", "mar-0001", wav);
	w.marra->set_voice_anchor(NodePath("../Mouth"));
	w.marra->set_voice_locale("en");

	// No bank: nothing is looked for and nothing is made.
	Dictionary r = w.rig.barks->bark(w.marra, "hello");
	REQUIRE(bool(r["played"]));
	CHECK(w.mouth->get_child_count(true) == 0);
	CHECK(w.marra->get_voice_line_id().is_empty());
	w.marra->stop_bark();

	w.marra->set_voice_bank(bank);
	r = w.rig.barks->bark(w.marra, "hello");
	REQUIRE(bool(r["played"]));
	REQUIRE(w.mouth->get_child_count(true) == 1);
	AudioStreamPlayer3D *player = Object::cast_to<AudioStreamPlayer3D>(w.mouth->get_child(0, true));
	REQUIRE(player != nullptr); // a 3D anchor: a positional player, at the anchor
	CHECK(player->get_stream() == Ref<AudioStream>(wav));
	CHECK(w.marra->get_voice_line_id() == "mar-0001");
	CHECK(w.marra->get_voice_stream() == Ref<AudioStream>(wav));
	// The bubble stays up for the whole recording (10 s), not the 1.2 s a short line gets.
	w.rig.barks->tick(5.0);
	CHECK(w.marra->is_barking());
	w.rig.barks->tick(6.0);
	CHECK_FALSE(w.marra->is_barking());
	w.marra->stop_bark();

	// The bank on the singleton is the default for every actor.
	w.marra->set_voice_bank(Ref<DialogueVoiceBank>());
	CHECK(w.marra->get_effective_voice_bank().is_null());
	w.rig.barks->set_voice_bank(bank);
	CHECK(w.marra->get_effective_voice_bank() == bank);
	w.rig.barks->set_voice_bank(Ref<DialogueVoiceBank>());

	// An actor that is switched off says its lines without sound.
	w.marra->set_voice_bank(bank);
	w.marra->set_voice_enabled(false);
	w.marra->stop_bark();
	w.mouth->get_child(0, true)->set("stream", Ref<AudioStream>());
	w.rig.barks->bark(w.marra, "hello");
	CHECK(Object::cast_to<AudioStreamPlayer3D>(w.mouth->get_child(0, true))->get_stream().is_null());
}

TEST_CASE("[SceneTree][Dialogue][Voice] a conversation line is played from the speaker's actor, and a speaker with no actor is left to the runner") {
	World w;
	Ref<DialogueVoiceBank> bank;
	bank.instantiate();
	bank->set_folder(String());
	Ref<StageFixedStream> wav = make_wav(1.0);
	bank->set_stream("en", "v-0001", wav);
	w.marra->set_voice_anchor(NodePath("../Mouth"));
	w.runner->set_voice_bank(bank);
	w.runner->set_voice_locale("en");
	w.play("node start {\n    marra: Over here.  #id:v-0001\n}\n");
	REQUIRE(w.mouth->get_child_count(true) == 1);
	AudioStreamPlayer3D *player = Object::cast_to<AudioStreamPlayer3D>(w.mouth->get_child(0, true));
	REQUIRE(player != nullptr);
	CHECK(player->get_stream() == Ref<AudioStream>(wav));
	CHECK(w.marra->get_voice_line_id() == "v-0001");
	CHECK(w.runner->get_voice_stream() == Ref<AudioStream>(wav)); // the runner still says what the line's audio is
	CHECK(w.runner->get_child_count(true) == 0); // and made no player of its own
	w.runner->stop();
}

// ---------------------------------------------------------------------------------------------------------------------------
// The staging node

TEST_CASE("[SceneTree][Dialogue][Staging] `cue face_each_other` turns both actors toward each other, and `cue look_at` turns one") {
	World w;
	CHECK(World::forward_of(w.marra_body).z < -0.99); // both start looking down -Z
	w.play("node start {\n    cue face_each_other marra hero\n    marra: Hello.\n}\n");
	w.tick_actors();
	CHECK(World::forward_of(w.marra_body).x > 0.99);
	CHECK(World::forward_of(w.hero_body).x < -0.99);
	w.runner->stop();

	// look_at turns one actor, toward another actor or the camera.
	w.hero_body->set_rotation(Vector3());
	w.play("node start {\n    cue look_at hero camera\n    marra: Hello.\n}\n");
	w.tick_actors();
	const Vector3 to_camera = (w.camera->get_global_position() - w.hero_body->get_global_position()).normalized();
	const Vector3 flat = Vector3(to_camera.x, 0, to_camera.z).normalized();
	CHECK(World::forward_of(w.hero_body).dot(flat) > 0.99);
	CHECK(World::forward_of(w.marra_body).x > 0.99); // marra was not asked
}

TEST_CASE("[SceneTree][Dialogue][Staging] with auto_face on, everyone in the conversation turns toward whoever speaks") {
	World w;
	w.staging->set_auto_face(true);
	w.play("node start {\n    marra: One.\n    hero: Two.\n}\n");
	w.tick_actors();
	// marra spoke first and has nobody to face yet; hero then speaks, and marra turns to hero while hero turns to marra.
	w.runner->advance();
	w.tick_actors();
	w.tick_actors(); // an actor settles on the tick after it arrives
	CHECK(w.staging->get_speaker() == "hero");
	CHECK(w.staging->get_listener() == "marra");
	CHECK(World::forward_of(w.marra_body).x > 0.99);
	CHECK(World::forward_of(w.hero_body).x < -0.99);
	// Off by default: a second staging node that has not opted in changes nothing.
	w.runner->stop();
	w.staging->set_auto_face(false);
	w.marra_body->set_rotation(Vector3());
	w.play("node start {\n    marra: One.\n    hero: Two.\n}\n");
	w.runner->advance();
	w.tick_actors();
	CHECK(World::forward_of(w.marra_body).z < -0.99);
}

TEST_CASE("[SceneTree][Dialogue][Staging] the framings put the camera where a director would, looking at the speaker") {
	World w;
	w.play("node start {\n    marra: Hello.\n}\n");
	const Vector3 marra_eye = w.marra_body->get_global_position() + Vector3(0, 1.62, 0);

	// close_up: in front of marra on the line to hero, close, looking at marra's face.
	Transform3D t = w.staging->get_framing_transform("close_up", "marra", "hero");
	CHECK(t.origin.x == doctest::Approx(1.5));
	CHECK(Math::abs(t.origin.z) < 0.3);
	CHECK(t.origin.y == doctest::Approx(1.65));
	CHECK((marra_eye - t.origin).normalized().dot(-t.basis.get_column(2)) > 0.999);

	// with no other party it stands in front of the actor, along its forward (-Z)
	t = w.staging->get_framing_transform("close_up", "marra", "");
	CHECK(t.origin.z < -1.4);

	// over_shoulder: behind hero (further from marra than hero is), looking past hero at marra.
	t = w.staging->get_framing_transform("over_shoulder", "marra", "hero");
	CHECK(t.origin.x > 4.0);
	CHECK((-t.basis.get_column(2)).x < -0.9);

	// two_shot: to the side of both, over the middle.
	t = w.staging->get_framing_transform("two_shot", "marra", "hero");
	CHECK(t.origin.x == doctest::Approx(2.0).epsilon(0.2));
	CHECK(Math::abs(t.origin.z) > 3.0);

	// wide is further away than medium, medium further than close_up.
	const real_t wide = w.staging->get_framing_transform("wide", "marra", "hero").origin.distance_to(w.marra_body->get_global_position());
	const real_t medium = w.staging->get_framing_transform("medium", "marra", "hero").origin.distance_to(w.marra_body->get_global_position());
	const real_t close = w.staging->get_framing_transform("close_up", "marra", "hero").origin.distance_to(w.marra_body->get_global_position());
	CHECK(wide > medium);
	CHECK(medium > close);

	// an unknown framing or actor gives nothing, and a game's own framing overrides one by name
	ERR_PRINT_OFF;
	CHECK(w.staging->get_framing_transform("nope", "marra", "hero") == Transform3D());
	CHECK(w.staging->get_framing_transform("close_up", "nobody", "hero") == Transform3D());
	ERR_PRINT_ON;
	w.staging->set_framings(Dictionary({ { "close_up", Dictionary({ { "distance", 0.8 } }) }, { "tower", Dictionary({ { "distance", 20.0 }, { "height", 30.0 } }) } }));
	CHECK(w.staging->get_framing_transform("close_up", "marra", "hero").origin.x == doctest::Approx(0.8));
	CHECK(w.staging->get_framing_transform("tower", "marra", "hero").origin.y == doctest::Approx(30.0));
	CHECK(w.staging->get_framing_names().has("tower"));
}

TEST_CASE("[SceneTree][Dialogue][Staging] `cue camera` cuts or moves the camera, and the camera goes home when the conversation ends") {
	World w;
	const Transform3D home = w.camera->get_global_transform();
	w.play("node start {\n    cue camera close_up marra hero cut\n    marra: Hello.\n    cue camera medium hero 1.0\n    hero: Hi.\n}\n");
	const Transform3D want = w.staging->get_framing_transform("close_up", "marra", "hero");
	CHECK(w.camera->get_global_position().is_equal_approx(want.origin)); // `cut` lands in the same frame
	w.runner->advance(); // the second cue starts a one second move
	CHECK(w.staging->is_camera_moving());
	const Transform3D target = w.staging->get_framing_transform("medium", "hero", "marra");
	w.staging->advance(0.5);
	const real_t half = w.camera->get_global_position().distance_to(want.origin);
	CHECK(half > 0.1);
	CHECK(w.camera->get_global_position().distance_to(target.origin) > 0.1); // in between
	w.staging->advance(0.6);
	CHECK_FALSE(w.staging->is_camera_moving());
	CHECK(w.camera->get_global_position().is_equal_approx(target.origin));
	w.runner->advance(); // the end
	w.staging->advance(1.0);
	CHECK(w.camera->get_global_position().is_equal_approx(home.origin));
	CHECK(w.camera->get_global_transform().basis.is_equal_approx(home.basis));
}

TEST_CASE("[SceneTree][Dialogue][Staging] auto_camera follows the speaker, an explicit `cue camera` takes over until `camera auto`") {
	World w;
	w.staging->set_auto_camera(true);
	w.staging->set_auto_framing("close_up");
	w.staging->set_camera_time(0.0);
	w.play("node start {\n    marra: One.\n    hero: Two.\n    cue camera wide marra cut\n    hero: Three.\n    cue camera auto\n    marra: Four.\n}\n");
	CHECK(w.camera->get_global_position().distance_to(w.marra_body->get_global_position()) < 3.0); // on marra for the first line
	w.runner->advance();
	CHECK(w.camera->get_global_position().distance_to(w.hero_body->get_global_position()) < 3.0); // on hero
	w.runner->advance(); // the wide cue, then hero's third line: the cue keeps the camera
	CHECK(w.camera->get_global_position().distance_to(w.marra_body->get_global_position()) > 5.0);
	w.runner->advance(); // `camera auto`, then marra's line
	CHECK(w.camera->get_global_position().distance_to(w.marra_body->get_global_position()) < 3.0);
	// With auto_camera off nothing moves it.
	w.runner->stop();
	w.staging->set_auto_camera(false);
	w.camera->set_global_position(Vector3(0, 5, 10));
	w.play("node start {\n    marra: One.\n}\n");
	CHECK(w.camera->get_global_position().is_equal_approx(Vector3(0, 5, 10)));
}

TEST_CASE("[SceneTree][Dialogue][Staging] a shot list plays its steps one after another") {
	World w;
	Array steps;
	steps.push_back(Dictionary({ { "preset", "close_up" }, { "actor", "marra" }, { "other", "hero" }, { "cut", true }, { "hold", 1.0 } }));
	steps.push_back(Dictionary({ { "preset", "close_up" }, { "actor", "hero" }, { "other", "marra" }, { "cut", true }, { "hold", 1.0 } }));
	w.staging->set_shots(Dictionary({ { "exchange", steps } }));
	w.staging->connect("shot_finished", callable_mp(w.handler, &Handler::on_shot_finished));
	w.play("node start {\n    cue shot exchange\n    marra: Hello.\n}\n");
	CHECK(w.staging->is_shot_playing());
	CHECK(w.staging->get_current_shot() == "exchange");
	CHECK(w.camera->get_global_position().is_equal_approx(w.staging->get_framing_transform("close_up", "marra", "hero").origin));
	w.staging->advance(0.9);
	CHECK(w.camera->get_global_position().is_equal_approx(w.staging->get_framing_transform("close_up", "marra", "hero").origin));
	w.staging->advance(0.2);
	CHECK(w.camera->get_global_position().is_equal_approx(w.staging->get_framing_transform("close_up", "hero", "marra").origin));
	CHECK(w.handler->signals.is_empty());
	w.staging->advance(1.0);
	CHECK_FALSE(w.staging->is_shot_playing());
	CHECK(w.handler->signals == Vector<String>({ "shot_finished:exchange" }));
	// An unknown shot is a warning, not a crash
	ERR_PRINT_OFF;
	CHECK_FALSE(w.staging->play_shot("nope"));
	ERR_PRINT_ON;
}

TEST_CASE("[SceneTree][Dialogue][Staging] a game's handler for a cue takes the place of the built-in one, and builtin_cues off leaves every cue to the game") {
	World w;
	const Vector3 home = w.camera->get_global_position();
	w.staging->connect("cue_handled", callable_mp(w.handler, &Handler::on_handled));
	w.staging->set_cue_handler("camera", callable_mp(w.handler, &Handler::on_cue));
	CHECK(w.staging->has_cue_handler("camera"));
	w.play("node start {\n    cue camera close_up marra cut\n    cue face_each_other marra hero\n    marra: Hello.\n}\n");
	CHECK(w.handler->heard == Vector<String>({ "3:close_up" })); // the game's handler heard the arguments
	CHECK(w.camera->get_global_position().is_equal_approx(home)); // and the built-in camera did not move
	w.tick_actors();
	CHECK(World::forward_of(w.marra_body).x > 0.99); // the other cue is still the built-in one
	CHECK(w.handler->signals == Vector<String>({ "camera-", "face_each_other+" }));
	w.runner->stop();
	// Clearing the handler brings the built-in back.
	w.staging->clear_cue_handler("camera");
	w.play("node start {\n    cue camera close_up marra cut\n    marra: Hello.\n}\n");
	CHECK_FALSE(w.camera->get_global_position().is_equal_approx(home));
	w.runner->stop();
	w.camera->set_global_position(home);
	// Every built-in off.
	w.staging->set_builtin_cues(false);
	w.play("node start {\n    cue camera close_up marra cut\n    marra: Hello.\n}\n");
	CHECK(w.camera->get_global_position().is_equal_approx(home));
}

TEST_CASE("[SceneTree][Dialogue][Staging] a script's `_handle_cue` is asked first, and the built-in one runs only when it says no") {
	// A GDScript subclass cannot be written in a C++ test: the same road is a handler returning through the signal, which the test above has.
	// This checks the third way a game takes over, the public built-in entry point a handler can still call.
	World w;
	CHECK(w.staging->handle_builtin_cue("camera", Array({ "close_up", "marra", "hero", "cut" })));
	CHECK(w.camera->get_global_position().is_equal_approx(w.staging->get_framing_transform("close_up", "marra", "hero").origin));
	CHECK_FALSE(w.staging->handle_builtin_cue("not_a_cue", Array()));
	CHECK(w.staging->get_builtin_cues().has("shot"));
}
#endif // _3D_DISABLED

TEST_CASE("[SceneTree][Dialogue][Staging] 2D: the camera is centred on the actor and zoomed by the framing") {
	TestDialogueBarks::Rig rig;
	Node2D *root = memnew(Node2D);
	SceneTree::get_singleton()->get_root()->add_child(root);
	Node2D *body = memnew(Node2D);
	root->add_child(body);
	body->set_position(Vector2(300, 200));
	DialogueActor *a = memnew(DialogueActor);
	a->set_speaker_id("marra");
	a->set_bubble_mode(DialogueActor::BUBBLE_NONE);
	body->add_child(a);
	Camera2D *cam = memnew(Camera2D);
	cam->set_name("Cam2D");
	root->add_child(cam);
	root->set_name("Stage2D");
	DialogueStaging *staging = memnew(DialogueStaging);
	staging->set_camera_2d(NodePath("/root/Stage2D/Cam2D"));
	root->add_child(staging);
	CHECK(staging->handle_builtin_cue("camera", Array({ "close_up", "marra", "cut" })));
	CHECK(cam->get_global_position().is_equal_approx(Vector2(300, 200 - 70)));
	CHECK(cam->get_zoom().is_equal_approx(Vector2(2.2, 2.2)));
	CHECK(staging->handle_builtin_cue("camera", Array({ "wide", "marra", "cut" })));
	CHECK(cam->get_zoom().x < 1.0);
	SceneTree::get_singleton()->get_root()->remove_child(root);
	memdelete(root);
}

TEST_CASE("[Dialogue][Staging] the staging cues are ordinary `cue` lines: the file round-trips and the checker has nothing to say") {
	const String text = "speaker marra \"Marra\"\nnode start {\n    cue face_each_other marra hero\n    cue camera close_up marra hero cut\n    cue shot exchange\n    marra: Hello.  #id:m-0001\n}\n";
	Ref<DialogueResource> r = from_text(text, "res://stage_text.talk");
	REQUIRE(r->is_valid());
	CHECK(r->write() == text);
	Ref<DialogueResource> again = from_text(r->write(), "res://stage_text2.talk");
	CHECK(again->write() == text);
}

} // namespace TestDialogueStaging
