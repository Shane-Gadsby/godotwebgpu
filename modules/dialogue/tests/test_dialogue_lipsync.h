/**************************************************************************/
/*  test_dialogue_lipsync.h                                               */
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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "scene/2d/sprite_2d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/resources/mesh.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_server.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/dialogue/dialogue_actor.h"
#include "modules/dialogue/dialogue_barks.h"
#include "modules/dialogue/dialogue_lipsync.h"
#include "modules/dialogue/dialogue_lipsync_track.h"
#include "modules/dialogue/dialogue_runner.h"
#include "modules/dialogue/dialogue_voice_bank.h"
#include "modules/dialogue/tests/test_dialogue.h"
#include "modules/dialogue/tests/test_dialogue_barks.h"

// Lip sync (task 764): Rhubarb's tracks read from text, found by line ID in the voice bank, the loudness fallback, and a mouth that follows.

namespace TestDialogueLipSync {

// Rhubarb's own sample of a TSV, then the JSON and the XML it writes for the same speech.
static const char *TSV = "0.00\tX\n0.05\tD\n0.27\tC\n0.31\tB\n0.43\tX\n";
static const char *JSON_TEXT = "{ \"metadata\": { \"soundFile\": \"mar-0001.wav\", \"duration\": 0.78 },\n"
							   "  \"mouthCues\": [\n"
							   "    { \"start\": 0.00, \"end\": 0.05, \"value\": \"X\" },\n"
							   "    { \"start\": 0.05, \"end\": 0.27, \"value\": \"D\" },\n"
							   "    { \"start\": 0.27, \"end\": 0.31, \"value\": \"C\" },\n"
							   "    { \"start\": 0.31, \"end\": 0.43, \"value\": \"B\" },\n"
							   "    { \"start\": 0.43, \"end\": 0.78, \"value\": \"X\" } ] }\n";
static const char *XML_TEXT = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<rhubarbResult>\n  <metadata><soundFile>mar-0001.wav</soundFile><duration>0.78</duration></metadata>\n"
							  "  <mouthCues>\n"
							  "    <mouthCue start=\"0.00\" end=\"0.05\">X</mouthCue>\n"
							  "    <mouthCue start=\"0.05\" end=\"0.27\">D</mouthCue>\n"
							  "    <mouthCue start=\"0.27\" end=\"0.31\">C</mouthCue>\n"
							  "    <mouthCue start=\"0.31\" end=\"0.43\">B</mouthCue>\n"
							  "    <mouthCue start=\"0.43\" end=\"0.78\">X</mouthCue>\n"
							  "  </mouthCues>\n</rhubarbResult>\n";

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

// A recording with no samples, for the scene tree tests (the audio server does not run there): the lip sync cannot measure it.
class LipFixedStream : public AudioStream {
	GDCLASS(LipFixedStream, AudioStream);

public:
	virtual Ref<AudioStreamPlayback> instantiate_playback() override { return Ref<AudioStreamPlayback>(); }
	virtual double get_length() const override { return 1.0; }
};

static String temp_dir(const String &p_name) {
	const String dir = TestUtils::get_temp_path(p_name + "_" + itos(OS::get_singleton()->get_ticks_usec()));
	DirAccess::make_dir_recursive_absolute(dir);
	return dir;
}

static void write_text(const String &p_path, const String &p_text) {
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

// 16-bit mono at 8 kHz: silence, then a loud tone, then a quiet one, then silence, a quarter of a second each.
static Ref<AudioStreamWAV> make_speech() {
	const int rate = 8000;
	const double amplitudes[4] = { 0.0, 0.9, 0.2, 0.0 };
	PackedByteArray data;
	for (int part = 0; part < 4; part++) {
		for (int i = 0; i < rate / 4; i++) {
			const double v = amplitudes[part] * Math::sin(Math::TAU * 220.0 * i / rate);
			const int16_t s = int16_t(v * 32767.0);
			data.push_back(uint8_t(s & 0xff));
			data.push_back(uint8_t((uint16_t(s) >> 8) & 0xff));
		}
	}
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(rate);
	wav->set_data(data);
	return wav;
}

TEST_CASE("[Dialogue][LipSync] a Rhubarb track reads from TSV, JSON and XML alike, and says where a mistake is") {
	const Vector<String> texts = { String(TSV), String(JSON_TEXT), String(XML_TEXT) };
	for (const String &text : texts) {
		Ref<DialogueLipSyncTrack> t;
		t.instantiate();
		REQUIRE(t->parse(text) == OK);
		CHECK(t->get_cue_count() == 5);
		CHECK(t->get_shape_at(0.0) == "X");
		CHECK(t->get_shape_at(0.05) == "D");
		CHECK(t->get_shape_at(0.2) == "D");
		CHECK(t->get_shape_at(0.28) == "C");
		CHECK(t->get_shape_at(0.35) == "B");
		CHECK(t->get_shape_at(0.5) == "X");
		CHECK(t->get_shape_at(99.0) == "X");
		CHECK(t->get_open_at(0.1) == doctest::Approx(1.0)); // D is wide open
		CHECK(t->get_open_at(0.5) == doctest::Approx(0.0));
		CHECK_FALSE(t->is_loudness_based());
	}
	// Mistakes: nothing is thrown, the message says which line, and a track that had cues keeps them.
	Ref<DialogueLipSyncTrack> t;
	t.instantiate();
	REQUIRE(t->parse(TSV) == OK);
	CHECK(t->parse("0.00\tX\n0.05\tZ\n") == ERR_PARSE_ERROR);
	CHECK(t->get_error_message().contains("line 2"));
	CHECK(t->get_error_message().contains("`Z`"));
	CHECK(t->parse("0.5\tA\n0.1\tB\n") == ERR_PARSE_ERROR);
	CHECK(t->get_error_message().contains("before"));
	CHECK(t->parse("hello\n") == ERR_PARSE_ERROR);
	CHECK(t->parse("{ \"nothing\": 1 }") == ERR_PARSE_ERROR);
	CHECK(t->parse("{ not json") == ERR_PARSE_ERROR);
	CHECK(t->parse("") == ERR_PARSE_ERROR);
	CHECK(t->parse("<rhubarbResult><mouthCues><mouthCue start=\"0.1\" end=\"0.2\">Q</mouthCue></mouthCues></rhubarbResult>") == ERR_PARSE_ERROR);
	CHECK(t->get_cue_count() == 5);
	// A track made by hand
	Ref<DialogueLipSyncTrack> hand;
	hand.instantiate();
	hand->add_cue(0.0, "a");
	hand->add_cue(0.5, "D", 1.0);
	CHECK(hand->get_shape_at(0.25) == "A");
	CHECK(hand->get_shape_at(0.6) == "D");
	CHECK(hand->get_shape_at(1.2) == "X");
	CHECK(hand->get_length() == doctest::Approx(1.0));
	// and it round-trips through its list
	Ref<DialogueLipSyncTrack> copy;
	copy.instantiate();
	copy->set_cue_list(hand->get_cue_list());
	CHECK(copy->get_shape_at(0.6) == "D");
}

TEST_CASE("[Dialogue][LipSync] the voice bank finds a track by line ID next to the audio, and a track made in code wins") {
	const String dir = temp_dir("dlg_lip");
	write_text(dir.path_join("voice/en/mar-0001.tsv"), TSV);
	write_text(dir.path_join("voice/en/mar-0002.json"), JSON_TEXT);
	write_text(dir.path_join("voice/de/mar-0001.tsv"), "0.0\tX\n0.1\tA\n0.2\tX\n");
	write_text(dir.path_join("voice/en/mar-0003.tsv"), "0.0\tQ\n"); // a broken file
	Ref<DialogueVoiceBank> bank;
	bank.instantiate();
	bank->set_folder(dir.path_join("voice"));

	CHECK(bank->get_lipsync_path("mar-0001", "en") == dir.path_join("voice/en/mar-0001.tsv"));
	CHECK(bank->has_lipsync("mar-0002", "en"));
	CHECK_FALSE(bank->has_lipsync("mar-0009", "en"));
	CHECK(bank->get_lipsync("mar-0009", "en").is_null()); // no file is not an error
	Ref<DialogueLipSyncTrack> t = bank->get_lipsync("mar-0001", "en");
	REQUIRE(t.is_valid());
	CHECK(t->get_shape_at(0.1) == "D");
	CHECK(t->get_source_path() == dir.path_join("voice/en/mar-0001.tsv"));
	CHECK(bank->get_lipsync("mar-0002", "en")->get_shape_at(0.1) == "D"); // JSON
	// the locale decides which file; de_AT falls to de
	CHECK(bank->get_lipsync("mar-0001", "de_AT")->get_shape_at(0.15) == "A");
	// a locale with no file of its own uses the fallback locale's
	CHECK(bank->get_lipsync("mar-0002", "fr")->get_shape_at(0.1) == "D");
	// a broken file is reported and the line falls back to the loudness
	ERR_PRINT_OFF;
	CHECK(bank->get_lipsync("mar-0003", "en").is_null());
	ERR_PRINT_ON;
	// made in code
	Ref<DialogueLipSyncTrack> made;
	made.instantiate();
	made->add_cue(0.0, "G", 1.0);
	bank->set_lipsync("en", "mar-0001", made);
	CHECK(bank->get_lipsync("mar-0001", "en") == made);
	bank->set_lipsync("en", "mar-0001", Ref<DialogueLipSyncTrack>());
	CHECK(bank->get_lipsync("mar-0001", "en") != made);
}

TEST_CASE("[Dialogue][LipSync][Audio] with no track the loudness of the recording opens the mouth: quiet is closed, a loud part is wide") {
	Ref<AudioStreamWAV> wav = make_speech();
	Ref<DialogueLipSyncTrack> t = DialogueLipSyncTrack::from_stream(wav);
	REQUIRE(t.is_valid());
	CHECK(t->is_loudness_based());
	CHECK(t->get_length() == doctest::Approx(1.0).epsilon(0.05));
	CHECK(t->get_shape_at(0.1) == "X"); // silence
	CHECK(t->get_open_at(0.1) == doctest::Approx(0.0));
	CHECK(t->get_shape_at(0.37) == "D"); // the loud tone
	CHECK(t->get_open_at(0.37) > 0.9);
	const String quiet = t->get_shape_at(0.62); // a quieter tone: partly open
	CHECK((quiet == "B" || quiet == "C"));
	CHECK(t->get_open_at(0.62) > 0.1);
	CHECK(t->get_open_at(0.62) < t->get_open_at(0.37));
	CHECK(t->get_shape_at(0.9) == "X");
	// A recording that is all silence stays shut, and a stream that cannot be read gives nothing.
	Ref<AudioStreamWAV> mute;
	mute.instantiate();
	mute->set_format(AudioStreamWAV::FORMAT_16_BITS);
	mute->set_mix_rate(8000);
	PackedByteArray zeros;
	zeros.resize(8000);
	zeros.fill(0);
	mute->set_data(zeros);
	Ref<DialogueLipSyncTrack> shut = DialogueLipSyncTrack::from_stream(mute);
	REQUIRE(shut.is_valid());
	CHECK(shut->get_shape_at(0.2) == "X");
	CHECK(DialogueLipSyncTrack::from_stream(Ref<AudioStream>()).is_null());
}

TEST_CASE("[Dialogue][LipSync][Audio] a lip sync with a recording and no track follows its loudness, and does nothing when the fallback is off") {
	DialogueLipSync *lip = memnew(DialogueLipSync);
	lip->set_smoothing(0.0);
	lip->set_loudness_fallback(false);
	lip->play("x", make_speech());
	CHECK_FALSE(lip->is_playing()); // no track and no fallback: the mouth stays shut
	lip->set_loudness_fallback(true);
	lip->play("x", make_speech());
	REQUIRE(lip->is_playing());
	CHECK(lip->get_track()->is_loudness_based());
	lip->advance(0.1);
	CHECK(lip->get_shape() == "X");
	lip->advance(0.27);
	CHECK(lip->get_shape() == "D");
	CHECK(lip->get_open() > 0.9);
	lip->advance(0.25);
	const String quiet = lip->get_shape(); // the quieter part
	CHECK((quiet == "B" || quiet == "C"));
	lip->advance(2.0); // the end of the line shuts the mouth by itself
	CHECK_FALSE(lip->is_playing());
	CHECK(lip->get_shape() == "X");
	memdelete(lip);
}

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Dialogue][LipSync] the mouth follows the track: blend shapes, a sprite frame, and a class a page can bind") {
	Node3D *root = memnew(Node3D);
	SceneTree::get_singleton()->get_root()->add_child(root);
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_blend_shape("viseme_d");
	mesh->add_blend_shape("viseme_c");
	mesh->add_blend_shape("jaw_open");
	MeshInstance3D *face = memnew(MeshInstance3D);
	face->set_name("Face");
	face->set_mesh(mesh);
	root->add_child(face);
	Sprite2D *sprite = memnew(Sprite2D);
	sprite->set_name("Mouth2D");
	sprite->set_hframes(9);
	root->add_child(sprite);
	DialogueLipSync *lip = memnew(DialogueLipSync);
	lip->set_smoothing(0.0); // jump, so the numbers below are exact
	lip->set_mesh(NodePath("../Face"));
	lip->set_blend_shapes(Dictionary({ { "D", "viseme_d" }, { "C", Dictionary({ { "viseme_c", 0.8 } }) } }));
	lip->set_open_blend_shape("jaw_open");
	lip->set_sprite(NodePath("../Mouth2D"));
	root->add_child(lip);
	const int d = face->find_blend_shape_by_name("viseme_d");
	const int c = face->find_blend_shape_by_name("viseme_c");
	const int jaw = face->find_blend_shape_by_name("jaw_open");
	REQUIRE(d >= 0);
	REQUIRE(c >= 0);
	REQUIRE(jaw >= 0);

	Ref<DialogueLipSyncTrack> t;
	t.instantiate();
	REQUIRE(t->parse(TSV) == OK);
	CHECK(lip->get_mouth_class() == "mouth-x");
	lip->play("mar-0001", Ref<AudioStream>(), t);
	CHECK(lip->is_playing());
	CHECK(lip->get_shape() == "X");
	lip->advance(0.1); // D
	CHECK(lip->get_shape() == "D");
	CHECK(lip->get_mouth_class() == "mouth-d");
	CHECK(face->get_blend_shape_value(d) == doctest::Approx(1.0));
	CHECK(face->get_blend_shape_value(c) == doctest::Approx(0.0));
	CHECK(face->get_blend_shape_value(jaw) == doctest::Approx(1.0));
	CHECK(sprite->get_frame() == 3); // the sheet runs A to H, then X
	lip->advance(0.2); // 0.3: C, with its 0.8 weight
	CHECK(lip->get_shape() == "C");
	CHECK(face->get_blend_shape_value(d) == doctest::Approx(0.0));
	CHECK(face->get_blend_shape_value(c) == doctest::Approx(0.8));
	CHECK(face->get_blend_shape_value(jaw) == doctest::Approx(0.6));
	CHECK(sprite->get_frame() == 2);
	// With smoothing the mouth takes a moment to get there.
	lip->set_smoothing(10.0);
	lip->advance(0.05); // 0.35: B, the weight of C falls but is not zero yet
	CHECK(lip->get_shape() == "B");
	CHECK(face->get_blend_shape_value(c) > 0.05);
	CHECK(face->get_blend_shape_value(c) < 0.8);
	// A game's own frames
	lip->set_frames(Dictionary({ { "B", 7 } }));
	lip->advance(0.0);
	CHECK(sprite->get_frame() == 7);
	// The end: the mouth shuts by itself and the line is over.
	lip->advance(1.0);
	CHECK_FALSE(lip->is_playing());
	CHECK(lip->get_shape() == "X");
	CHECK(face->get_blend_shape_value(jaw) == doctest::Approx(0.0));
	CHECK(face->get_blend_shape_value(d) == doctest::Approx(0.0));
	// stop() shuts it at once
	lip->play_track(t, 0.1);
	lip->advance(0.0);
	CHECK(lip->get_shape() == "D");
	lip->stop();
	CHECK(lip->get_shape() == "X");
	CHECK(face->get_blend_shape_value(jaw) == doctest::Approx(0.0));
	// With no track and a stream that cannot be measured, nothing moves and nothing is an error.
	lip->play("x", Ref<AudioStream>(memnew(LipFixedStream)));
	CHECK_FALSE(lip->is_playing());
	lip->play_track(t);
	CHECK(lip->is_playing());
	lip->set_enabled(false);
	CHECK_FALSE(lip->is_playing());
	SceneTree::get_singleton()->get_root()->remove_child(root);
	memdelete(root);
}

TEST_CASE("[SceneTree][Dialogue][LipSync] an actor's bark with a recording moves its mouth by the bank's track, or by loudness when the bank has none") {
	DummyAudioServer audio;
	TestDialogueBarks::Rig rig;
	rig.add("speaker marra \"Marra\"\npool hello {\n    marra: Hello.  [if false]  #id:mar-0009\n    marra: Hello there.  #id:mar-0001\n}\n");
	Node3D *body = memnew(Node3D);
	SceneTree::get_singleton()->get_root()->add_child(body);
	DialogueActor *actor = memnew(DialogueActor);
	actor->set_speaker_id("marra");
	actor->set_bubble_mode(DialogueActor::BUBBLE_NONE);
	actor->set_voice_auto_play(false);
	actor->set_voice_locale("en");
	body->add_child(actor);
	DialogueLipSync *lip = memnew(DialogueLipSync);
	lip->set_smoothing(0.0);
	actor->add_child(lip); // under the actor: it finds it
	Ref<DialogueVoiceBank> bank;
	bank.instantiate();
	bank->set_folder(String());
	Ref<LipFixedStream> speech;
	speech.instantiate();
	bank->set_stream("en", "mar-0001", speech);
	actor->set_voice_bank(bank);
	CHECK(actor->get_mouth_class() == "mouth-x");

	// No track in the bank and a recording that cannot be measured: the mouth stays shut and nothing is an error.
	Dictionary r = rig.barks->bark(actor, "hello");
	REQUIRE(bool(r["played"]));
	CHECK_FALSE(lip->is_playing());
	CHECK(actor->get_mouth_class() == "mouth-x");
	actor->stop_bark();

	// A track in the bank wins over the loudness.
	Ref<DialogueLipSyncTrack> t;
	t.instantiate();
	REQUIRE(t->parse(TSV) == OK);
	bank->set_lipsync("en", "mar-0001", t);
	rig.barks->tick(30.0);
	r = rig.barks->bark(actor, "hello");
	REQUIRE(bool(r["played"]));
	CHECK(lip->get_track() == t);
	lip->advance(0.3);
	CHECK(actor->get_mouth_shape() == "C");
	CHECK(actor->get_mouth_open() == doctest::Approx(0.6));
	actor->stop_bark(); // interrupted: the mouth shuts
	CHECK_FALSE(lip->is_playing());
	CHECK(actor->get_mouth_class() == "mouth-x");
	// and with the fallback off and no track, a line leaves the mouth shut
	rig.barks->tick(30.0);
	bank->set_lipsync("en", "mar-0001", Ref<DialogueLipSyncTrack>());
	lip->set_loudness_fallback(false);
	r = rig.barks->bark(actor, "hello");
	CHECK_FALSE(lip->is_playing());
	CHECK(actor->get_mouth_class() == "mouth-x");
	actor->stop_bark();
	body->remove_child(actor);
	memdelete(actor);
	SceneTree::get_singleton()->get_root()->remove_child(body);
	memdelete(body);
}
#endif // _3D_DISABLED

TEST_CASE("[SceneTree][Dialogue][LipSync] a conversation's line moves the runner's mouth, a line with no audio shuts it, and the end of the conversation shuts it too") {
	Ref<DialogueVoiceBank> bank;
	bank.instantiate();
	bank->set_folder(String());
	Ref<LipFixedStream> speech;
	speech.instantiate();
	bank->set_stream("en", "v-0001", speech);
	Ref<DialogueLipSyncTrack> t;
	t.instantiate();
	REQUIRE(t->parse(TSV) == OK);
	bank->set_lipsync("en", "v-0001", t);
	Node *root = memnew(Node);
	SceneTree::get_singleton()->get_root()->add_child(root);
	DialogueRunner *run = memnew(DialogueRunner);
	run->set_voice_bank(bank);
	run->set_voice_locale("en");
	run->set_voice_auto_play(false); // the sound is a hand test: what moves the mouth is the line, not the player
	root->add_child(run);
	DialogueLipSync *lip = memnew(DialogueLipSync);
	lip->set_smoothing(0.0);
	lip->set_runner(NodePath("../DialogueRunner"));
	run->set_name("DialogueRunner");
	root->add_child(lip);
	Ref<DialogueResource> r = TestDialogue::from_text("speaker a \"A\"\nnode start {\n    a: With audio.  #id:v-0001\n    a: Without.  #id:v-0002\n    a: With again.  #id:v-0001\n}\n", "res://lip_test.talk");
	REQUIRE(run->start(r, "start") == OK);
	CHECK(lip->is_playing());
	lip->advance(0.1);
	CHECK(run->get_mouth_class() == "mouth-d");
	run->advance(); // a line with no recording
	CHECK_FALSE(lip->is_playing());
	CHECK(run->get_mouth_class() == "mouth-x");
	run->advance();
	CHECK(lip->is_playing());
	lip->advance(0.3);
	CHECK(run->get_mouth_class() == "mouth-c");
	run->stop();
	CHECK_FALSE(lip->is_playing());
	CHECK(run->get_mouth_class() == "mouth-x");
	SceneTree::get_singleton()->get_root()->remove_child(root);
	memdelete(root);
}

} // namespace TestDialogueLipSync
