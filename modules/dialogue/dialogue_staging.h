/**************************************************************************/
/*  dialogue_staging.h                                                    */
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

#include "core/math/transform_3d.h"
#include "core/object/gdvirtual.gen.h"
#include "core/templates/hash_map.h"
#include "core/variant/typed_array.h"
#include "scene/main/node.h"

class DialogueActor;
class DialogueRunner;
class Camera2D;
class Camera3D;

// Default staging for a conversation (task 763): the things a `cue` line asks the game for so often that every game writes them again.
// Add one to the scene, point `runner` at a DialogueRunner and the cues below are handled (a game that wants something else sets a handler
// for the cue, or overrides `_handle_cue`):
//
//   cue face_each_other marra hero         the two turn toward each other
//   cue look_at marra crate                 one actor turns toward another actor, or `camera`
//   cue camera close_up marra hero 0.8      the camera moves to a framing of marra (with hero as the other party) in 0.8 s; `cut` is no time
//   cue camera auto                         back to following the speaker when `auto_camera` is on
//   cue shot interrogation                  plays the steps of `shots["interrogation"]` one after another
//   cue camera_reset                        the camera goes back to where it was when the conversation started
//
// `auto_face` and `auto_camera` do the first and the camera cue by themselves on every line. Nothing here is on until a game adds the node.
class DialogueStaging : public Node {
	GDCLASS(DialogueStaging, Node);

	struct Move {
		bool active = false;
		double elapsed = 0.0;
		double duration = 0.0;
		Transform3D from_3d;
		Transform3D to_3d;
		real_t from_fov = 0.0;
		real_t to_fov = 0.0;
		Vector2 from_pos;
		Vector2 to_pos;
		Vector2 from_zoom = Vector2(1, 1);
		Vector2 to_zoom = Vector2(1, 1);
		bool is_3d = true;
		ObjectID camera;
	};

	NodePath runner_path;
	ObjectID runner_id;
	NodePath camera_3d_path;
	NodePath camera_2d_path;
	bool builtin_cues = true;
	bool auto_face = false;
	bool auto_camera = false;
	String auto_framing = "medium";
	double camera_time = 0.5;
	bool restore_camera = true;
	Dictionary framings;
	Dictionary shots;
	HashMap<String, Callable> handlers;

	// What the conversation is doing
	Vector<String> participants;
	String speaker;
	String listener;
	bool camera_manual = false;
	Move move;
	bool camera_saved = false;
	bool saved_is_3d = true;
	Transform3D saved_xf;
	real_t saved_fov = 0.0;
	Vector2 saved_pos;
	Vector2 saved_zoom = Vector2(1, 1);
	ObjectID saved_camera;
	String shot_name;
	Array shot_steps;
	int shot_index = 0;
	double shot_wait = 0.0;

	void _connect_runner();
	void _disconnect_runner();
	void _on_started(const String &p_file, const String &p_node);
	void _on_line_started(const Dictionary &p_line);
	void _on_finished(const String &p_reason);
	void _on_cue(const String &p_name, const Array &p_args);
	DialogueActor *_find_actor(const String &p_who) const;
	Node *_target_node(const String &p_what) const;
	Camera3D *_camera_3d() const;
	Camera2D *_camera_2d() const;
	Dictionary _preset(const String &p_name) const;
	void _save_camera(bool p_3d);
	void _begin_move(const Move &p_move);
	void _apply_move(double p_delta);
	void _step_shot(double p_delta);
	void _start_shot_step();
	void _update_process();

protected:
	static void _bind_methods();
	void _notification(int p_what);

	GDVIRTUAL2R(bool, _handle_cue, String, Array)

public:
	// What the cues do, callable from code too
	bool handle_builtin_cue(const String &p_name, const Array &p_args);
	void face_each_other(const PackedStringArray &p_who);
	void look_at(const String &p_who, const String &p_what);
	// Moves the camera to a framing of an actor. p_time < 0 is `camera_time`, 0 is a cut. Returns false when the actor or a camera is missing.
	bool move_camera(const String &p_preset, const String &p_actor = "speaker", const String &p_other = String(), double p_time = -1.0);
	// Where the 3D camera would stand: for a game's own camera and for tests. An invalid Transform3D is returned for an unknown preset or actor.
	Transform3D get_framing_transform(const String &p_preset, const String &p_actor, const String &p_other = String()) const;
	bool play_shot(const String &p_name);
	void stop_shot();
	bool is_shot_playing() const { return !shot_name.is_empty(); }
	String get_current_shot() const { return shot_name; }
	void reset_camera(double p_time = -1.0);
	bool is_camera_moving() const { return move.active; }
	// Advances a camera move and a shot by p_delta seconds (the node does it every frame itself).
	void advance(double p_delta);

	void set_cue_handler(const String &p_cue, const Callable &p_handler);
	void clear_cue_handler(const String &p_cue);
	bool has_cue_handler(const String &p_cue) const { return handlers.has(p_cue); }
	PackedStringArray get_builtin_cues() const;
	PackedStringArray get_framing_names() const;

	String get_speaker() const { return speaker; }
	String get_listener() const { return listener; }
	PackedStringArray get_participants() const { return participants; }
	void reset_conversation();

	void set_runner(const NodePath &p_path);
	NodePath get_runner() const { return runner_path; }
	void attach(DialogueRunner *p_runner);
	void set_camera_3d(const NodePath &p_path) { camera_3d_path = p_path; }
	NodePath get_camera_3d_path() const { return camera_3d_path; }
	void set_camera_2d(const NodePath &p_path) { camera_2d_path = p_path; }
	NodePath get_camera_2d_path() const { return camera_2d_path; }
	void set_builtin_cues(bool p_on) { builtin_cues = p_on; }
	bool get_builtin_cues_enabled() const { return builtin_cues; }
	void set_auto_face(bool p_on) { auto_face = p_on; }
	bool get_auto_face() const { return auto_face; }
	void set_auto_camera(bool p_on) { auto_camera = p_on; }
	bool get_auto_camera() const { return auto_camera; }
	void set_auto_framing(const String &p_name) { auto_framing = p_name; }
	String get_auto_framing() const { return auto_framing; }
	void set_camera_time(double p_seconds) { camera_time = MAX(p_seconds, 0.0); }
	double get_camera_time() const { return camera_time; }
	void set_restore_camera(bool p_on) { restore_camera = p_on; }
	bool get_restore_camera() const { return restore_camera; }
	void set_framings(const Dictionary &p_framings) { framings = p_framings; }
	Dictionary get_framings() const { return framings; }
	void set_shots(const Dictionary &p_shots) { shots = p_shots; }
	Dictionary get_shots() const { return shots; }
};
