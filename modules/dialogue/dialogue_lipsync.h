/**************************************************************************/
/*  dialogue_lipsync.h                                                    */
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

#include "dialogue_lipsync_track.h"

#include "core/templates/hash_map.h"
#include "scene/main/node.h"

class DialogueActor;
class DialogueRunner;
class DialogueVoiceBank;
class MeshInstance3D;

// A mouth that follows what is said (task 764). Put it next to (or under) a DialogueActor, or point it at a DialogueRunner, and every
// line with a recording moves the mouth: by the line's Rhubarb track when the voice bank has one (`<line id>.tsv` or `.json` next to the
// audio), by the loudness of the recording when it has not, and not at all for a line with no audio.
//
// What moves is up to the game, and any of these work together:
//   - blend shapes on a MeshInstance3D (`blend_shapes`: a shape letter to a blend shape name, or `open_blend_shape`: one jaw shape that opens),
//   - the frame of a sprite (`sprite` and `frames`),
//   - a CSS class on an HTML portrait, through `mouth_class` on this node, on the DialogueActor or on the DialogueRunner (`mouth-a` to `mouth-x`).
class DialogueLipSync : public Node {
	GDCLASS(DialogueLipSync, Node);

	NodePath actor_path;
	NodePath runner_path;
	ObjectID actor_id;
	ObjectID runner_id;
	bool enabled = true;
	bool loudness_fallback = true;
	double smoothing = 24.0; // 1 / seconds, how fast the mouth reaches a shape; 0 jumps
	NodePath mesh_path;
	Dictionary blend_shapes;
	String open_blend_shape;
	NodePath sprite_path;
	Dictionary frames;

	// What it is doing
	Ref<DialogueLipSyncTrack> track;
	String line_id;
	bool playing = false;
	double time = 0.0;
	String shape = "X";
	float open = 0.0f;
	float shape_weights[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 1 };

	void _connect_sources();
	void _disconnect_sources();
	void _start_line(const String &p_line_id, const Ref<AudioStream> &p_stream, const Ref<DialogueVoiceBank> &p_bank, const String &p_locale);
	void _on_actor_voice_started(const String &p_line_id, const Ref<AudioStream> &p_stream);
	void _on_runner_voice_started(const String &p_line_id, const Ref<AudioStream> &p_stream);
	void _on_voice_finished(const String &p_line_id);
	void _on_voice_missing(const String &p_line_id);
	void _on_runner_finished(const String &p_reason);
	void _on_runner_choices(const Array &p_choices);
	void _on_bark_ended(const Dictionary &p_line, bool p_interrupted);
	void _apply();
	void _set_shape(const String &p_shape, float p_open);
	void _update_process();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	// Starts a line by hand: with the track it should use, or with none to use the loudness of the stream (if `loudness_fallback`).
	void play(const String &p_line_id, const Ref<AudioStream> &p_stream, const Ref<DialogueLipSyncTrack> &p_track = Ref<DialogueLipSyncTrack>());
	void play_track(const Ref<DialogueLipSyncTrack> &p_track, double p_from = 0.0);
	void stop();
	bool is_playing() const { return playing; }
	// Moves the mouth by p_delta seconds (the node does it every frame itself while a line plays).
	void advance(double p_delta);
	// Where the mouth is now, for a game that draws it itself.
	String get_shape() const { return shape; }
	float get_open() const { return open; }
	String get_mouth_class() const { return "mouth-" + shape.to_lower(); }
	Ref<DialogueLipSyncTrack> get_track() const { return track; }
	String get_line_id() const { return line_id; }
	double get_time() const { return time; }

	void set_actor(const NodePath &p_path);
	NodePath get_actor() const { return actor_path; }
	void set_runner(const NodePath &p_path);
	NodePath get_runner() const { return runner_path; }
	void attach_actor(DialogueActor *p_actor);
	void attach_runner(DialogueRunner *p_runner);
	void set_enabled(bool p_on);
	bool is_enabled() const { return enabled; }
	void set_loudness_fallback(bool p_on) { loudness_fallback = p_on; }
	bool is_loudness_fallback() const { return loudness_fallback; }
	void set_smoothing(double p_rate) { smoothing = MAX(p_rate, 0.0); }
	double get_smoothing() const { return smoothing; }
	void set_mesh(const NodePath &p_path) { mesh_path = p_path; }
	NodePath get_mesh() const { return mesh_path; }
	void set_blend_shapes(const Dictionary &p_map) { blend_shapes = p_map; }
	Dictionary get_blend_shapes() const { return blend_shapes; }
	void set_open_blend_shape(const String &p_name) { open_blend_shape = p_name; }
	String get_open_blend_shape() const { return open_blend_shape; }
	void set_sprite(const NodePath &p_path) { sprite_path = p_path; }
	NodePath get_sprite() const { return sprite_path; }
	void set_frames(const Dictionary &p_frames) { frames = p_frames; }
	Dictionary get_frames() const { return frames; }
};
